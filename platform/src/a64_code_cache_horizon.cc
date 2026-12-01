#include "a64_code_cache_horizon.h"

#include <switch.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

#include "xenia/base/math.h"
#include "xenia/base/memory.h"
#include "xenia/cpu/backend/a64/a64_code_cache.h"

// Horizon A64 code cache.
//
// Edge's code cache assumes a file mapping with a separate RW and RX view, with
// the RX view at 0xA0000000. Horizon has no mmap, but libnx jitCreate() already
// provides exactly the two-view model: a writable alias and an executable one.
// This implementation replaces CodeCacheBase::Initialize() and points the
// cache's write/execute bases at the libnx aliases.
//
// W^X: jitCreate() returns a writable buffer immediately, but the executable
// view only exists after jitTransitionToExecutable(). That transition covers
// the whole buffer, so it is done once here and never reversed. Code writes go
// through the RW alias at any time; each write then cleans the D-cache by the
// RW address and invalidates the I-cache by the RX address. This is the same
// maintenance sequence the standalone jitprobe verified.
//
// Indirection: fast mode needs the code and table below 4 GiB and fixed
// addresses, neither of which Horizon can supply (libnx placed the JIT buffers
// at 0x47A810000 / 0x6317BE000 under Ryubing). The cache therefore always uses
// the encoded path. The encodings only need targets within the cache (rel32)
// or the 64-bit external side table, so an arbitrary RX address is fine.
//
// The 512 MiB indirection table is committed up front. Horizon cannot reserve
// without committing, and Edge's layout ties slot offset to
// (guest_address - 0x80000000), so a sparse smaller table would need an
// upstream change. The cost is documented in docs/PLATFORM.md.

namespace xe {
namespace cpu {
namespace backend {
namespace a64 {

namespace {

std::atomic<int> g_last_jit_type{-1};
std::atomic<size_t> g_last_jit_size{0};
std::atomic<int> g_last_init_result{0};
std::atomic<size_t> g_last_create_ticks{0};
std::atomic<size_t> g_last_transition_ticks{0};
std::atomic<size_t> g_last_table_ticks{0};

class HorizonA64CodeCache final : public A64CodeCache {
 public:
  ~HorizonA64CodeCache() override {
    if (jit_created_) {
      jitClose(&jit_);
      jit_created_ = false;
    }
    if (indirection_table_base_) {
      xe::memory::DeallocFixed(indirection_table_base_, kIndirectionTableSize,
                               xe::memory::DeallocationType::kRelease);
      indirection_table_base_ = nullptr;
    }
  }

  bool Initialize() override {
    // The code cache keeps Edge's 1 GiB capacity constant: CheckCapacity() in
    // CodeCacheBase is tied to it, and a smaller buffer would silently write
    // past its end.
    g_last_init_result.store(0, std::memory_order_relaxed);
    g_last_create_ticks.store(0, std::memory_order_relaxed);
    g_last_transition_ticks.store(0, std::memory_order_relaxed);
    g_last_table_ticks.store(0, std::memory_order_relaxed);
    const uint64_t create_start = svcGetSystemTick();
    Result rc = jitCreate(&jit_, kGeneratedCodeSize);
    g_last_create_ticks.store(
        static_cast<size_t>(svcGetSystemTick() - create_start),
        std::memory_order_relaxed);
    if (R_FAILED(rc)) {
      g_last_init_result.store(static_cast<int>(rc), std::memory_order_relaxed);
      return false;
    }
    jit_created_ = true;
    g_last_jit_type.store(static_cast<int>(jit_.type), std::memory_order_relaxed);
    g_last_jit_size.store(jit_.size, std::memory_order_relaxed);

    generated_code_write_base_ = static_cast<uint8_t*>(jitGetRwAddr(&jit_));
    generated_code_execute_base_ = static_cast<uint8_t*>(jitGetRxAddr(&jit_));
    if (!generated_code_write_base_ || !generated_code_execute_base_) {
      g_last_init_result.store(-1, std::memory_order_relaxed);
      return false;
    }

    // One whole-buffer transition to make the RX view live. Never reversed:
    // writes continue through the RW alias while the RX view stays mapped.
    const uint64_t transition_start = svcGetSystemTick();
    rc = jitTransitionToExecutable(&jit_);
    g_last_transition_ticks.store(
        static_cast<size_t>(svcGetSystemTick() - transition_start),
        std::memory_order_relaxed);
    if (R_FAILED(rc)) {
      g_last_init_result.store(static_cast<int>(rc), std::memory_order_relaxed);
      return false;
    }

    // The JIT buffer is fully committed and writable already; stop
    // CodeCacheBase from trying to commit it in 16 MiB steps.
    generated_code_commit_mark_.store(jit_.size);

    // Indirection table. All chunks are pre-committed, so the base class's
    // per-chunk commit path is a no-op and newly reached slots already hold
    // zero (the encoded offset of the resolve thunk at cache offset 0).
    const uint64_t table_start = svcGetSystemTick();
    indirection_table_base_ = static_cast<uint8_t*>(xe::memory::AllocFixed(
        nullptr, kIndirectionTableSize,
        xe::memory::AllocationType::kReserveCommit,
        xe::memory::PageAccess::kReadWrite));
    g_last_table_ticks.store(
        static_cast<size_t>(svcGetSystemTick() - table_start),
        std::memory_order_relaxed);
    if (!indirection_table_base_) {
      g_last_init_result.store(-2, std::memory_order_relaxed);
      return false;
    }
    indirection_table_actual_base_ =
        reinterpret_cast<uintptr_t>(indirection_table_base_);
    indirection_table_base_bias_ =
        indirection_table_actual_base_ -
        static_cast<uintptr_t>(kIndirectionTableBase);
    encoded_indirection_ = true;

    indirection_committed_.assign((kIndirectionChunkCount + 63) / 64,
                                  ~uint64_t(0));

    external_indirection_targets_ =
        std::make_unique<uint64_t[]>(kIndirectionExternalCapacity);
    if (!external_indirection_targets_) {
      g_last_init_result.store(-3, std::memory_order_relaxed);
      return false;
    }
    external_indirection_target_count_.store(0, std::memory_order_relaxed);

    generated_code_map_.reserve(kMaximumFunctionCount);
    file_name_ = "nxbox_code_cache";
    return true;
  }

  // Called by CodeCacheBase after every write and patch. Both aliases are
  // permanently mapped, so this is cache maintenance only, not a W^X toggle.
  void FlushCodeRange(void* address, size_t size) override {
    if (!size || !generated_code_write_base_ || !jit_created_) {
      return;
    }
    auto* write_address = static_cast<uint8_t*>(address);
    const ptrdiff_t offset = write_address - generated_code_write_base_;
    if (offset < 0 || static_cast<size_t>(offset) + size > jit_.size) {
      // Never expected; flush the caller's range rather than skip it.
      armDCacheFlush(write_address, size);
      return;
    }
    armDCacheFlush(write_address, size);
    armICacheInvalidate(generated_code_execute_base_ + offset, size);
  }

 private:
  Jit jit_{};
  bool jit_created_ = false;
};

}  // namespace

std::unique_ptr<A64CodeCache> A64CodeCache::Create() {
  return std::make_unique<HorizonA64CodeCache>();
}

int HorizonCodeCacheJitType() { return g_last_jit_type.load(); }

size_t HorizonCodeCacheSize() { return g_last_jit_size.load(); }

int HorizonCodeCacheLastResult() { return g_last_init_result.load(); }

size_t HorizonCodeCacheCreateTicks() { return g_last_create_ticks.load(); }

size_t HorizonCodeCacheTransitionTicks() {
  return g_last_transition_ticks.load();
}

size_t HorizonCodeCacheTableTicks() { return g_last_table_ticks.load(); }

}  // namespace a64
}  // namespace backend
}  // namespace cpu
}  // namespace xe
