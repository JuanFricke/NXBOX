#pragma once

#include <cstddef>
#include <cstdint>

// Horizon guest memory prototype.
//
// Edge's Memory assumes one contiguous host mapping of the guest address space
// (membase + guest_address). Horizon cannot reserve 4.5 GiB without committing
// it, so NXBOX is moving to a 4 KiB page table:
//
//   host = table[guest >> 12] + (guest & 0xFFF)
//
// This class owns the table, the physical pool, and a separate virtual-heap
// pool. It is the first piece of the Horizon Memory backend: allocation, the
// three physical mirrors, protection flags, and lookup. The A64 emitter still
// uses the old fastmem path; wiring the table into it is the next step (see
// docs/GUEST_MEMORY.md).
//
// Virtual pages are never returned to the pool by UnmapRange yet. Guests
// allocate in large ranges and a title's working set is small, so a bump
// allocator is enough until a title proves otherwise.

namespace nxbox {

class GuestMemory {
 public:
  static constexpr size_t kPageSize = 0x1000;
  static constexpr size_t kGuestPageCount = 0x100000;  // 4 GiB / 4 KiB

  static constexpr uint32_t kFlagPresent = 1u << 0;
  static constexpr uint32_t kFlagWritable = 1u << 1;
  static constexpr uint32_t kFlagMmio = 1u << 2;

  GuestMemory() = default;
  ~GuestMemory();

  GuestMemory(const GuestMemory&) = delete;
  GuestMemory& operator=(const GuestMemory&) = delete;

  bool Initialize(size_t physical_size, size_t virtual_pool_size);
  void Shutdown();

  // Maps a guest range to fresh virtual-pool pages (zeroed).
  bool MapRange(uint32_t guest_address, size_t size, bool writable);

  // Maps physical pool pages at 0xA0000000, 0xC0000000 and 0xE0000000.
  // physical_offset must be page aligned. The 0xE0000000 view starts at
  // physical 0x1000, matching Edge's map_info.
  bool MapPhysicalRange(uint32_t physical_offset, size_t size);

  bool UnmapRange(uint32_t guest_address, size_t size);
  bool ProtectRange(uint32_t guest_address, size_t size, bool writable);

  // Returns the host pointer, or null if the page is not mapped.
  void* Translate(uint32_t guest_address) const;
  uint32_t Flags(uint32_t guest_address) const;
  bool IsMapped(uint32_t guest_address) const;

  size_t physical_size() const { return physical_size_; }
  size_t virtual_size() const { return virtual_size_; }
  size_t virtual_used() const { return virtual_used_; }

  uint64_t* table() { return table_; }
  const uint64_t* table() const { return table_; }

 private:
  bool AllocVirtualPages(size_t count, uint8_t** out);
  bool MapPage(uint32_t guest_address, uint8_t* host, uint32_t flags);

  uint64_t* table_ = nullptr;
  uint8_t* physical_pool_ = nullptr;
  size_t physical_size_ = 0;
  uint8_t* virtual_pool_ = nullptr;
  size_t virtual_size_ = 0;
  size_t virtual_used_ = 0;
};

}  // namespace nxbox
