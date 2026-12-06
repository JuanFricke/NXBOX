// Reduced XAM launch-data surface for the loader-only kernel.
//
// The full XamModule is not part of this slice. This module registers the two
// real launch-data exports (XamLoaderGetLaunchDataSize and
// XamLoaderGetLaunchData) on "xam.xex" so a guest XEX can import and call them
// through the normal XexModule import path. It is not the product XAM.

#ifndef NXBOX_LAUNCH_DATA_MODULE_HORIZON_H_
#define NXBOX_LAUNCH_DATA_MODULE_HORIZON_H_

#include <cstdint>
#include <vector>

#include "xenia/cpu/export_resolver.h"
#include "xenia/kernel/kernel_module.h"

namespace nxbox {

class LaunchDataModule : public xe::kernel::KernelModule {
 public:
  LaunchDataModule(xe::Emulator* emulator,
                   xe::kernel::KernelState* kernel_state);
  ~LaunchDataModule() override;

  void set_launch_data(std::vector<uint8_t> launch_data);
  const std::vector<uint8_t>& launch_data() const { return launch_data_; }

  uint32_t size_calls() const { return size_calls_; }
  uint32_t data_calls() const { return data_calls_; }
  void note_size_call() { ++size_calls_; }
  void note_data_call() { ++data_calls_; }

  static LaunchDataModule* shared() { return shared_; }

 private:
  static LaunchDataModule* shared_;

  std::vector<xe::cpu::Export*> exports_by_ordinal_;
  xe::cpu::Export size_export_;
  xe::cpu::Export data_export_;
  std::vector<uint8_t> launch_data_;
  uint32_t size_calls_ = 0;
  uint32_t data_calls_ = 0;
};

}  // namespace nxbox

#endif  // NXBOX_LAUNCH_DATA_MODULE_HORIZON_H_
