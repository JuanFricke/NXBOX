#include "guest_memory_horizon.h"

#include <cstdlib>
#include <cstring>

#include <malloc.h>

namespace nxbox {

namespace {

constexpr uintptr_t kPageMask = ~uintptr_t(GuestMemory::kPageSize - 1);
constexpr uint32_t kFlagMask =
    GuestMemory::kFlagPresent | GuestMemory::kFlagWritable |
    GuestMemory::kFlagMmio;

size_t RoundUp(size_t value, size_t alignment) {
  return (value + alignment - 1) & ~(alignment - 1);
}

}  // namespace

GuestMemory::~GuestMemory() { Shutdown(); }

bool GuestMemory::Initialize(size_t physical_size, size_t virtual_pool_size) {
  if (table_ || physical_pool_ || virtual_pool_) {
    return false;
  }
  physical_size = RoundUp(physical_size, kPageSize);
  virtual_pool_size = RoundUp(virtual_pool_size, kPageSize);
  if (!physical_size || !virtual_pool_size) {
    return false;
  }
  table_ = static_cast<uint64_t*>(
      memalign(kPageSize, kGuestPageCount * sizeof(uint64_t)));
  if (!table_) {
    return false;
  }
  std::memset(table_, 0, kGuestPageCount * sizeof(uint64_t));
  physical_pool_ = static_cast<uint8_t*>(memalign(kPageSize, physical_size));
  virtual_pool_ = static_cast<uint8_t*>(memalign(kPageSize, virtual_pool_size));
  if (!physical_pool_ || !virtual_pool_) {
    std::free(physical_pool_);
    physical_pool_ = nullptr;
    std::free(virtual_pool_);
    virtual_pool_ = nullptr;
    std::free(table_);
    table_ = nullptr;
    return false;
  }
  std::memset(physical_pool_, 0, physical_size);
  std::memset(virtual_pool_, 0, virtual_pool_size);
  physical_size_ = physical_size;
  virtual_size_ = virtual_pool_size;
  virtual_used_ = 0;
  return true;
}

void GuestMemory::Shutdown() {
  std::free(table_);
  table_ = nullptr;
  std::free(physical_pool_);
  physical_pool_ = nullptr;
  std::free(virtual_pool_);
  virtual_pool_ = nullptr;
  physical_size_ = 0;
  virtual_size_ = 0;
  virtual_used_ = 0;
}

bool GuestMemory::AllocVirtualPages(size_t count, uint8_t** out) {
  const size_t bytes = count * kPageSize;
  if (!virtual_pool_ || virtual_used_ + bytes > virtual_size_) {
    return false;
  }
  *out = virtual_pool_ + virtual_used_;
  virtual_used_ += bytes;
  return true;
}

bool GuestMemory::MapPage(uint32_t guest_address, uint8_t* host,
                          uint32_t flags) {
  if (!table_ || (guest_address & (kPageSize - 1))) {
    return false;
  }
  const uint32_t page = guest_address >> 12;
  if (page >= kGuestPageCount) {
    return false;
  }
  table_[page] = reinterpret_cast<uint64_t>(host) |
                 static_cast<uint64_t>(flags & kFlagMask) | kFlagPresent;
  return true;
}

bool GuestMemory::MapRange(uint32_t guest_address, size_t size, bool writable) {
  if (!table_ || !size || (guest_address & (kPageSize - 1))) {
    return false;
  }
  size = RoundUp(size, kPageSize);
  const size_t pages = size / kPageSize;
  if (guest_address / kPageSize + pages > kGuestPageCount) {
    return false;
  }

  uint8_t* host = nullptr;
  // Repeated commits of the same range (Memory::Reset then a new suite) must
  // not allocate fresh pool pages.
  bool all_mapped = true;
  for (size_t i = 0; i < pages; ++i) {
    if (!IsMapped(guest_address + static_cast<uint32_t>(i * kPageSize))) {
      all_mapped = false;
      break;
    }
  }
  if (all_mapped) {
    return ProtectRange(guest_address, size, writable);
  }
  if (!AllocVirtualPages(pages, &host)) {
    return false;
  }
  std::memset(host, 0, size);
  const uint32_t flags = writable ? kFlagWritable : 0;
  for (size_t i = 0; i < pages; ++i) {
    if (!MapPage(guest_address + static_cast<uint32_t>(i * kPageSize),
                 host + i * kPageSize, flags)) {
      return false;
    }
  }
  return true;
}

bool GuestMemory::MapPhysicalRange(uint32_t physical_offset, size_t size) {
  if (!table_ || !size || (physical_offset & (kPageSize - 1)) ||
      physical_offset + size > physical_size_) {
    return false;
  }

  // 0xA0000000 and 0xC0000000 start at physical 0; the 0xE0000000 view
  // starts at physical 0x1000.
  const uint32_t mirrors[] = {0xA0000000u, 0xC0000000u};
  for (uint32_t mirror : mirrors) {
    for (size_t offset = 0; offset < size; offset += kPageSize) {
      if (!MapPage(mirror + physical_offset + static_cast<uint32_t>(offset),
                   physical_pool_ + physical_offset + offset, kFlagWritable)) {
        return false;
      }
    }
  }

  constexpr uint32_t kEBase = 0xE0000000u;
  constexpr uint32_t kESkip = 0x1000u;
  if (physical_offset + size > kESkip) {
    const size_t start = physical_offset > kESkip ? physical_offset : kESkip;
    for (size_t offset = start; offset < physical_offset + size;
         offset += kPageSize) {
      const uint32_t guest = kEBase + static_cast<uint32_t>(offset - kESkip);
      if (!MapPage(guest, physical_pool_ + offset, kFlagWritable)) {
        return false;
      }
    }
  }
  return true;
}

bool GuestMemory::UnmapRange(uint32_t guest_address, size_t size) {
  if (!table_ || !size || (guest_address & (kPageSize - 1))) {
    return false;
  }
  size = RoundUp(size, kPageSize);
  const size_t pages = size / kPageSize;
  if (guest_address / kPageSize + pages > kGuestPageCount) {
    return false;
  }
  for (size_t i = 0; i < pages; ++i) {
    table_[(guest_address >> 12) + i] = 0;
  }
  return true;
}

bool GuestMemory::ProtectRange(uint32_t guest_address, size_t size,
                               bool writable) {
  if (!table_ || !size || (guest_address & (kPageSize - 1))) {
    return false;
  }
  size = RoundUp(size, kPageSize);
  const size_t pages = size / kPageSize;
  if (guest_address / kPageSize + pages > kGuestPageCount) {
    return false;
  }
  for (size_t i = 0; i < pages; ++i) {
    uint64_t& entry = table_[(guest_address >> 12) + i];
    if (!(entry & kFlagPresent)) {
      return false;
    }
  }
  for (size_t i = 0; i < pages; ++i) {
    uint64_t& entry = table_[(guest_address >> 12) + i];
    entry &= ~uint64_t(kFlagWritable);
    if (writable) {
      entry |= kFlagWritable;
    }
  }
  return true;
}

void* GuestMemory::Translate(uint32_t guest_address) const {
  if (!table_) {
    return nullptr;
  }
  const uint64_t entry = table_[guest_address >> 12];
  if (!(entry & kFlagPresent)) {
    return nullptr;
  }
  const uintptr_t host = static_cast<uintptr_t>(entry) & kPageMask;
  return reinterpret_cast<void*>(host + (guest_address & (kPageSize - 1)));
}

uint32_t GuestMemory::Flags(uint32_t guest_address) const {
  if (!table_) {
    return 0;
  }
  return static_cast<uint32_t>(table_[guest_address >> 12] & kFlagMask);
}

bool GuestMemory::IsMapped(uint32_t guest_address) const {
  return table_ && (table_[guest_address >> 12] & kFlagPresent);
}

}  // namespace nxbox
