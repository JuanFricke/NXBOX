#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "guest_memory_horizon.h"
#include "third_party/mbedtls/include/mbedtls/aes.h"
#include "third_party/mbedtls/include/mbedtls/sha1.h"
#include "xenia/cpu/backend/a64/a64_backend.h"
#include "xenia/cpu/processor.h"
#include "xenia/cpu/thread_state.h"
#include "xenia/cpu/xex_module.h"
#include "xenia/memory.h"

namespace {

using nxbox::GuestMemory;

FILE* g_file = nullptr;
int g_failures = 0;

void Line(const char* fmt, ...) {
  char buffer[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);
  if (g_file) {
    fprintf(g_file, "%s\n", buffer);
    fflush(g_file);
    fsync(fileno(g_file));
  }
  svcOutputDebugString(buffer, std::strlen(buffer));
  svcOutputDebugString("\n", 1);
}

void Check(bool ok, const char* what) {
  Line("%s %s", ok ? "PASS" : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

bool MapCallback(void* context, uint32_t guest_address, size_t size,
                 bool writable) {
  return static_cast<GuestMemory*>(context)->MapRange(guest_address, size,
                                                      writable);
}

bool ProtectCallback(void* context, uint32_t guest_address, size_t size,
                     bool writable) {
  return static_cast<GuestMemory*>(context)->ProtectRange(
      guest_address, size, writable);
}

void CheckCrypto() {
  // FIPS 180-1 SHA-1("abc").
  static const uint8_t kSha1Abc[20] = {
      0xA9, 0x99, 0x3E, 0x36, 0x47, 0x06, 0x81, 0x6A, 0xBA, 0x3E,
      0x25, 0x71, 0x78, 0x50, 0xC2, 0x6C, 0x9C, 0xD0, 0xD8, 0x9D};
  uint8_t digest[20] = {};
  mbedtls_sha1(reinterpret_cast<const uint8_t*>("abc"), 3, digest);
  Check(std::memcmp(digest, kSha1Abc, sizeof(digest)) == 0,
        "mbedtls SHA-1 known answer");

  // NIST SP 800-38A AES-128-CBC first block (decrypt direction, as the XEX
  // loader uses it).
  static const uint8_t kKey[16] = {0x2B, 0x7E, 0x15, 0x16, 0x28, 0xAE,
                                   0xD2, 0xA6, 0xAB, 0xF7, 0x15, 0x88,
                                   0x09, 0xCF, 0x4F, 0x3C};
  static const uint8_t kIv[16] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
                                  0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
                                  0x0C, 0x0D, 0x0E, 0x0F};
  static const uint8_t kCipher[16] = {0x76, 0x49, 0xAB, 0xAC, 0x81, 0x19,
                                      0xB2, 0x46, 0xCE, 0xE9, 0x8E, 0x9B,
                                      0x12, 0xE9, 0x19, 0x7D};
  static const uint8_t kPlain[16] = {0x6B, 0xC1, 0xBE, 0xE2, 0x2E, 0x40,
                                     0x9F, 0x96, 0xE9, 0x3D, 0x7E, 0x11,
                                     0x73, 0x93, 0x17, 0x2A};
  mbedtls_aes_context aes;
  mbedtls_aes_init(&aes);
  uint8_t iv[16];
  std::memcpy(iv, kIv, sizeof(iv));
  uint8_t plain[16] = {};
  const bool ok = mbedtls_aes_setkey_dec(&aes, kKey, 128) == 0 &&
                  mbedtls_aes_crypt_cbc(&aes, MBEDTLS_AES_DECRYPT,
                                        sizeof(kCipher), iv, kCipher,
                                        plain) == 0 &&
                  std::memcmp(plain, kPlain, sizeof(plain)) == 0;
  mbedtls_aes_free(&aes);
  Check(ok, "mbedtls AES-128-CBC known answer");
}

bool ReadFile(const char* path, std::vector<uint8_t>* out) {
  FILE* file = fopen(path, "rb");
  if (!file) {
    return false;
  }
  fseek(file, 0, SEEK_END);
  const long size = ftell(file);
  fseek(file, 0, SEEK_SET);
  if (size <= 0) {
    fclose(file);
    return false;
  }
  out->resize(static_cast<size_t>(size));
  const size_t read = fread(out->data(), 1, out->size(), file);
  fclose(file);
  return read == out->size();
}

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/xextest.log", "w");

  Line("NXBOX XEX loader test");
  CheckCrypto();

  std::vector<uint8_t> xex_data;
  Check(ReadFile("sdmc:/nxbox/test.xex", &xex_data), "read test.xex");
  if (xex_data.empty()) {
    Line("missing sdmc:/nxbox/test.xex");
    std::_Exit(1);
  }

  GuestMemory guest;
  Check(guest.Initialize(64 * 1024 * 1024, 64 * 1024 * 1024),
        "guest memory initialized");

  xe::Memory memory;
  xe::Memory::HorizonMemoryHooks hooks{};
  hooks.context = &guest;
  hooks.map = &MapCallback;
  hooks.unmap = nullptr;
  hooks.protect = &ProtectCallback;
  memory.SetHorizonMemory(hooks, guest.table());
  Check(memory.Initialize(), "Memory::Initialize (page table)");

  auto processor = std::make_unique<xe::cpu::Processor>(&memory, nullptr);
  auto backend = std::make_unique<xe::cpu::backend::a64::A64Backend>();
  Check(processor->Setup(std::move(backend)), "Processor::Setup");

  auto* heap = memory.LookupHeap(0x82000000u);
  Check(heap != nullptr, "0x82000000 heap");
  if (!heap) {
    std::_Exit(1);
  }
  Check(heap->AllocFixed(0x82200000u, 0x10000, 0x10000,
                         xe::kMemoryAllocationReserve |
                             xe::kMemoryAllocationCommit,
                         xe::kMemoryProtectRead | xe::kMemoryProtectWrite),
        "allocate stack/PCR pages");

  auto xex = std::make_unique<xe::cpu::XexModule>(processor.get(), nullptr);
  Check(xex->Load("test", "sdmc:/nxbox/test.xex", xex_data.data(),
                  xex_data.size()),
        "XexModule::Load");
  if (!xex->LoadContinue()) {
    Line("XexModule::LoadContinue failed");
  }
  Check(xex->loaded(), "XEX marked loaded");
  const uint32_t base_address = xex->base_address();
  const uint32_t image_size = xex->image_size();
  Line("base=0x%08x image_size=0x%x", base_address, image_size);

  Check(processor->AddModule(std::move(xex)), "AddModule");

  processor->backend()->CommitExecutableRange(0x82010000u, 0x82020000u);

  auto thread_state = std::make_unique<xe::cpu::ThreadState>(
      processor.get(), 0x100, 0x82200000u, 0x821FF000u);
  auto* fn = processor->ResolveFunction(0x82010000u);
  Check(fn != nullptr, "ResolveFunction(0x82010000)");
  if (fn) {
    auto* context = thread_state->context();
    context->lr = 0xBCBCBCBCu;
    fn->Call(thread_state.get(), 0xBCBCBCBCu);
    Line("r3 = 0x%llx", static_cast<unsigned long long>(context->r[3]));
    Check(context->r[3] == 42, "XEX entry returned 42 in r3");
  }

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
    g_file = nullptr;
  }
  std::_Exit(g_failures == 0 ? 0 : 1);
  return 0;
}
