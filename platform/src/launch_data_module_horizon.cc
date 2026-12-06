#include "launch_data_module_horizon.h"

#include <algorithm>
#include <cstring>

#include "xenia/base/memory.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/memory.h"

namespace nxbox {

using xe::X_RESULT;

namespace {

// The ordinals Edge's xam_table.inc assigns to the launch-data exports.
constexpr uint16_t kGetLaunchDataSizeOrdinal = 0x01A7;
constexpr uint16_t kGetLaunchDataOrdinal = 0x01A8;

void GetLaunchDataSizeShim(xe::cpu::ppc::PPCContext* context) {
  LaunchDataModule* module = LaunchDataModule::shared();
  const uint32_t size_ptr = static_cast<uint32_t>(context->r[3]);
  if (!module || !size_ptr) {
    context->r[3] = X_ERROR_INVALID_PARAMETER;
    return;
  }
  module->note_size_call();
  auto* memory = module->kernel_state()->memory();
  const uint32_t size = static_cast<uint32_t>(module->launch_data().size());
  xe::store_and_swap<uint32_t>(memory->TranslateVirtual(size_ptr), size);
  context->r[3] = size ? X_ERROR_SUCCESS : X_ERROR_NOT_FOUND;
}

void GetLaunchDataShim(xe::cpu::ppc::PPCContext* context) {
  LaunchDataModule* module = LaunchDataModule::shared();
  const uint32_t buffer_ptr = static_cast<uint32_t>(context->r[3]);
  const uint32_t buffer_size = static_cast<uint32_t>(context->r[4]);
  if (!module || !buffer_ptr || !buffer_size) {
    context->r[3] = X_ERROR_INVALID_PARAMETER;
    return;
  }
  const auto& launch_data = module->launch_data();
  if (launch_data.empty()) {
    context->r[3] = X_ERROR_NOT_FOUND;
    return;
  }
  module->note_data_call();
  const uint32_t copy_size = std::min<uint32_t>(
      static_cast<uint32_t>(launch_data.size()), buffer_size);
  auto* memory = module->kernel_state()->memory();
  std::memcpy(memory->TranslateVirtual(buffer_ptr), launch_data.data(),
              copy_size);
  // The console hands launch data out once so it can't reach the next title.
  module->set_launch_data({});
  context->r[3] = X_ERROR_SUCCESS;
}

}  // namespace

LaunchDataModule* LaunchDataModule::shared_ = nullptr;

LaunchDataModule::LaunchDataModule(xe::Emulator* emulator,
                                   xe::kernel::KernelState* kernel_state)
    : KernelModule(kernel_state, "xam.xex"),
      exports_by_ordinal_(kGetLaunchDataOrdinal + 1, nullptr),
      size_export_(kGetLaunchDataSizeOrdinal, xe::cpu::Export::Type::kFunction,
                   "XamLoaderGetLaunchDataSize",
                   xe::cpu::ExportTag::kImplemented),
      data_export_(kGetLaunchDataOrdinal, xe::cpu::Export::Type::kFunction,
                   "XamLoaderGetLaunchData",
                   xe::cpu::ExportTag::kImplemented) {
  (void)emulator;
  shared_ = this;

  exports_by_ordinal_[kGetLaunchDataSizeOrdinal] = &size_export_;
  exports_by_ordinal_[kGetLaunchDataOrdinal] = &data_export_;

  auto* resolver = kernel_state->processor()->export_resolver();
  if (resolver) {
    resolver->RegisterTable("xam.xex", &exports_by_ordinal_);
    resolver->SetFunctionMapping(
        "xam.xex", kGetLaunchDataSizeOrdinal,
        reinterpret_cast<xe::cpu::ExportTrampoline>(&GetLaunchDataSizeShim));
    resolver->SetFunctionMapping(
        "xam.xex", kGetLaunchDataOrdinal,
        reinterpret_cast<xe::cpu::ExportTrampoline>(&GetLaunchDataShim));
  }
}

LaunchDataModule::~LaunchDataModule() {
  if (shared_ == this) {
    shared_ = nullptr;
  }
}

void LaunchDataModule::set_launch_data(std::vector<uint8_t> launch_data) {
  launch_data_ = std::move(launch_data);
}

}  // namespace nxbox
