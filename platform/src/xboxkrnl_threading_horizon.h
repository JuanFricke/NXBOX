// Reduced xboxkrnl.exe threading surface for the Horizon kernel-lite path.
//
// This is not the full xboxkrnl module. It registers the first real exports a
// title needs to create a second guest thread: ExCreateThread and
// KeWaitForSingleObject. They run through the real XThread and GuestScheduler;
// the module only supplies the guest-visible export table and argument
// marshalling. Created threads are retained so the probe can inspect their
// KTHREAD after they exit.

#ifndef NXBOX_XBOXKRNL_THREADING_HORIZON_H_
#define NXBOX_XBOXKRNL_THREADING_HORIZON_H_

#include <cstdint>
#include <vector>

#include "xenia/cpu/export_resolver.h"
#include "xenia/kernel/kernel_module.h"
#include "xenia/kernel/xthread.h"

namespace nxbox {

class XboxkrnlThreadingModule : public xe::kernel::KernelModule {
 public:
  XboxkrnlThreadingModule(xe::Emulator* emulator,
                          xe::kernel::KernelState* kernel_state);
  ~XboxkrnlThreadingModule() override;

  static XboxkrnlThreadingModule* shared() { return shared_; }

  const std::vector<xe::kernel::object_ref<xe::kernel::XThread>>&
  created_threads() const {
    return created_threads_;
  }
  uint32_t create_calls() const { return create_calls_; }
  uint32_t wait_calls() const { return wait_calls_; }

  void note_create_call() { ++create_calls_; }
  void note_wait_call() { ++wait_calls_; }
  void retain_created_thread(xe::kernel::XThread* thread);

 private:
  static XboxkrnlThreadingModule* shared_;

  std::vector<xe::cpu::Export*> exports_by_ordinal_;
  xe::cpu::Export create_export_;
  xe::cpu::Export wait_export_;
  std::vector<xe::kernel::object_ref<xe::kernel::XThread>> created_threads_;
  uint32_t create_calls_ = 0;
  uint32_t wait_calls_ = 0;
};

}  // namespace nxbox

#endif  // NXBOX_XBOXKRNL_THREADING_HORIZON_H_
