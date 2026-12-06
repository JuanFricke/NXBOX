#include "xboxkrnl_threading_horizon.h"

#include <algorithm>

#include "xenia/base/memory.h"
#include "xenia/cpu/ppc/ppc_context.h"
#include "xenia/kernel/kernel_state.h"
#include "xenia/kernel/util/object_table.h"
#include "xenia/kernel/xboxkrnl/xboxkrnl_threading.h"
#include "xenia/memory.h"

namespace nxbox {

using xe::X_STATUS;
using xe::cpu::ppc::PPCContext;
using xe::kernel::XThread;

namespace {

// Ordinals from Edge's xboxkrnl_table.inc at the pinned commit.
constexpr uint16_t kExCreateThreadOrdinal = 0x000D;
constexpr uint16_t kKeWaitForSingleObjectOrdinal = 0x00B0;

void ExCreateThreadShim(PPCContext* context) {
  XboxkrnlThreadingModule* module = XboxkrnlThreadingModule::shared();
  if (!module) {
    context->r[3] = X_STATUS_UNSUCCESSFUL;
    return;
  }
  module->note_create_call();

  auto* kernel_state = module->kernel_state();
  auto* memory = kernel_state->memory();
  const uint32_t handle_ptr = static_cast<uint32_t>(context->r[3]);
  const uint32_t stack_size = static_cast<uint32_t>(context->r[4]);
  const uint32_t thread_id_ptr = static_cast<uint32_t>(context->r[5]);
  const uint32_t xapi_thread_startup = static_cast<uint32_t>(context->r[6]);
  const uint32_t start_address = static_cast<uint32_t>(context->r[7]);
  const uint32_t start_context = static_cast<uint32_t>(context->r[8]);
  const uint32_t creation_flags = static_cast<uint32_t>(context->r[9]);

  // ExCreateThread gains a KTHREAD pointer with ReturnKThreadPtr, otherwise a
  // handle. A system thread lives in the system process; a title thread in the
  // title process, matching Edge's full implementation.
  const uint32_t thread_process =
      (creation_flags & xe::kernel::xboxkrnl::SystemThread)
          ? kernel_state->GetSystemProcess()
          : kernel_state->GetTitleProcess();
  auto* target_process =
      memory->TranslateVirtual<xe::kernel::X_KPROCESS*>(thread_process);
  uint32_t actual_stack_size =
      stack_size ? stack_size : uint32_t(target_process->kernel_stack_size);
  actual_stack_size =
      std::max<uint32_t>(0x4000, (actual_stack_size + 0xFFF) & 0xFFFFF000u);

  auto thread = xe::kernel::object_ref<XThread>(new XThread(
      kernel_state, actual_stack_size, xapi_thread_startup, start_address,
      start_context, creation_flags, true, false, thread_process));

  const X_STATUS result = thread->Create();
  if (XFAILED(result)) {
    context->r[3] = result;
    return;
  }

  module->retain_created_thread(thread.get());

  if (handle_ptr) {
    const uint32_t value =
        (creation_flags & xe::kernel::xboxkrnl::ReturnKThreadPtr)
            ? thread->guest_object()
            : thread->handle();
    xe::store_and_swap<uint32_t>(memory->TranslateVirtual(handle_ptr), value);
  }
  if (thread_id_ptr) {
    xe::store_and_swap<uint32_t>(memory->TranslateVirtual(thread_id_ptr),
                                 thread->thread_id());
  }
  context->r[3] = X_STATUS_SUCCESS;
}

void KeWaitForSingleObjectShim(PPCContext* context) {
  XboxkrnlThreadingModule* module = XboxkrnlThreadingModule::shared();
  if (!module) {
    context->r[3] = X_STATUS_UNSUCCESSFUL;
    return;
  }
  module->note_wait_call();

  auto* kernel_state = module->kernel_state();
  auto* memory = kernel_state->memory();
  const uint32_t object_ptr = static_cast<uint32_t>(context->r[3]);
  const uint32_t wait_reason = static_cast<uint32_t>(context->r[4]);
  const uint32_t processor_mode = static_cast<uint32_t>(context->r[5]);
  const uint32_t alertable = static_cast<uint32_t>(context->r[6]);
  const uint32_t timeout_ptr = static_cast<uint32_t>(context->r[7]);

  if (!object_ptr) {
    context->r[3] = X_STATUS_INVALID_PARAMETER;
    return;
  }

  // A KTHREAD pointer is an allocated object body. No HostToGuestVirtual
  // reverse lookup is needed, which the page-table memory mode does not have.
  auto object = kernel_state->object_table()->LookupAllocatedBody(object_ptr);
  if (!object) {
    context->r[3] = X_STATUS_INVALID_HANDLE;
    return;
  }

  uint64_t timeout = 0;
  if (timeout_ptr) {
    timeout = xe::load_and_swap<uint64_t>(memory->TranslateVirtual(timeout_ptr));
  }
  const X_STATUS result =
      object->Wait(wait_reason, processor_mode, alertable,
                   timeout_ptr ? &timeout : nullptr);
  context->r[3] = result;
}

}  // namespace

XboxkrnlThreadingModule* XboxkrnlThreadingModule::shared_ = nullptr;

XboxkrnlThreadingModule::XboxkrnlThreadingModule(
    xe::Emulator* emulator, xe::kernel::KernelState* kernel_state)
    : KernelModule(kernel_state, "xboxkrnl.exe"),
      exports_by_ordinal_(kKeWaitForSingleObjectOrdinal + 1, nullptr),
      create_export_(kExCreateThreadOrdinal, xe::cpu::Export::Type::kFunction,
                     "ExCreateThread", xe::cpu::ExportTag::kImplemented),
      wait_export_(kKeWaitForSingleObjectOrdinal,
                   xe::cpu::Export::Type::kFunction, "KeWaitForSingleObject",
                   xe::cpu::ExportTag::kImplemented) {
  (void)emulator;
  shared_ = this;

  exports_by_ordinal_[kExCreateThreadOrdinal] = &create_export_;
  exports_by_ordinal_[kKeWaitForSingleObjectOrdinal] = &wait_export_;

  auto* resolver = kernel_state->processor()->export_resolver();
  if (resolver) {
    resolver->RegisterTable("xboxkrnl.exe", &exports_by_ordinal_);
    resolver->SetFunctionMapping(
        "xboxkrnl.exe", kExCreateThreadOrdinal,
        reinterpret_cast<xe::cpu::ExportTrampoline>(&ExCreateThreadShim));
    resolver->SetFunctionMapping(
        "xboxkrnl.exe", kKeWaitForSingleObjectOrdinal,
        reinterpret_cast<xe::cpu::ExportTrampoline>(&KeWaitForSingleObjectShim));
  }
}

XboxkrnlThreadingModule::~XboxkrnlThreadingModule() {
  if (shared_ == this) {
    shared_ = nullptr;
  }
}

void XboxkrnlThreadingModule::retain_created_thread(XThread* thread) {
  created_threads_.emplace_back(thread);
}

}  // namespace nxbox
