#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <memory>

#include "xenia/base/threading.h"

namespace {

using namespace std::chrono_literals;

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

}  // namespace

int main(int, char**) {
  fsdevMountSdmc();
  mkdir("sdmc:/nxbox", 0777);
  g_file = fopen("sdmc:/nxbox/threadtest.log", "w");

  Line("NXBOX threading probe");

  const uint64_t sleep_start = svcGetSystemTick();
  xe::threading::Sleep(10ms);
  const uint64_t sleep_ticks = svcGetSystemTick() - sleep_start;
  Line("sleep 10ms -> %llu ticks (~%llu ms)",
       static_cast<unsigned long long>(sleep_ticks),
       static_cast<unsigned long long>(sleep_ticks / 19200));
  Check(sleep_ticks >= 9 * 19200, "sleep at least 9 ms");

  Check(xe::threading::current_thread_system_id() != 0,
        "current thread id is nonzero");

  const auto tls = xe::threading::AllocateTlsHandle();
  Check(tls != xe::threading::kInvalidTlsHandle, "allocate TLS handle");
  Check(xe::threading::SetTlsValue(tls, 0x1234u), "set TLS value");
  Check(xe::threading::GetTlsValue(tls) == 0x1234u, "get TLS value");
  Check(xe::threading::FreeTlsHandle(tls), "free TLS handle");

  auto manual = xe::threading::Event::CreateManualResetEvent(false);
  Check(xe::threading::Wait(manual.get(), 50ms) ==
            xe::threading::WaitResult::kTimeout,
        "manual event starts unsignaled");
  manual->Set();
  Check(xe::threading::Wait(manual.get(), 1000ms) ==
            xe::threading::WaitResult::kSuccess,
        "manual event wait after Set");
  manual->Reset();
  Check(xe::threading::Wait(manual.get(), 20ms) ==
            xe::threading::WaitResult::kTimeout,
        "manual event reset");

  auto auto_event = xe::threading::Event::CreateAutoResetEvent(false);
  auto_event->Set();
  Check(xe::threading::Wait(auto_event.get(), 1000ms) ==
            xe::threading::WaitResult::kSuccess,
        "auto event first wait");
  Check(xe::threading::Wait(auto_event.get(), 50ms) ==
            xe::threading::WaitResult::kTimeout,
        "auto event consumed by one wait");

  auto semaphore = xe::threading::Semaphore::Create(1, 2);
  Check(xe::threading::Wait(semaphore.get(), 1000ms) ==
            xe::threading::WaitResult::kSuccess,
        "semaphore initial count");
  Check(xe::threading::Wait(semaphore.get(), 30ms) ==
            xe::threading::WaitResult::kTimeout,
        "semaphore exhausted");
  Check(semaphore->Release(1, nullptr), "semaphore release");
  Check(xe::threading::Wait(semaphore.get(), 1000ms) ==
            xe::threading::WaitResult::kSuccess,
        "semaphore after release");

  auto mutant = xe::threading::Mutant::Create(true);
  Check(xe::threading::Wait(mutant.get(), 0ms) ==
            xe::threading::WaitResult::kSuccess,
        "mutant recursive acquire");
  Check(mutant->Release(), "mutant release one");
  Check(mutant->Release(), "mutant release two");
  Check(!mutant->Release(), "mutant release without ownership fails");

  auto thread_event = xe::threading::Event::CreateAutoResetEvent(false);
  bool thread_ran = false;
  bool thread_saw_current = false;
  auto thread = xe::threading::Thread::Create(
      {}, [&]() {
        thread_ran = true;
        thread_saw_current =
            xe::threading::Thread::GetCurrentThread() != nullptr;
        thread_event->Set();
      });
  Check(thread != nullptr, "thread create");
  if (thread) {
    Check(thread->system_id() != 0, "thread has a system id");
    Check(xe::threading::Wait(thread_event.get(), 2000ms) ==
              xe::threading::WaitResult::kSuccess,
          "thread ran and signaled");
    Check(xe::threading::Wait(thread.get(), 2000ms) ==
              xe::threading::WaitResult::kSuccess,
          "thread join");
    Check(thread_ran && thread_saw_current, "thread saw current thread");
    thread.reset();
  }

  // Fibers: adopt the calling thread, run two fibers cooperatively, restart
  // one. A fiber pointer is only valid while the unique_ptr is alive.
  auto thread_fiber = xe::threading::Fiber::CreateFromThread();
  Check(thread_fiber != nullptr, "fiber adopt current thread");
  Check(xe::threading::Fiber::GetCurrentFiber() == thread_fiber.get(),
        "current fiber is the adopted thread");

  int fiber_sequence = 0;
  bool fiber_a_finished = false;
  xe::threading::Fiber* fiber_b_ptr = nullptr;
  xe::threading::Fiber* main_fiber = thread_fiber.get();

  auto fiber_a = xe::threading::Fiber::Create({}, [&]() {
    fiber_sequence = fiber_sequence * 10 + 1;
    fiber_b_ptr->SwitchTo();
    fiber_sequence = fiber_sequence * 10 + 4;
    main_fiber->SwitchTo();
    fiber_a_finished = true;
  });
  auto fiber_b = xe::threading::Fiber::Create({}, [&]() {
    fiber_sequence = fiber_sequence * 10 + 2;
    main_fiber->SwitchTo();
  });
  fiber_b_ptr = fiber_b.get();

  Check(fiber_a != nullptr && fiber_b != nullptr, "fiber create");
  if (fiber_a && fiber_b) {
    fiber_a->SwitchTo();
    Check(fiber_sequence == 12, "fiber switch order A then B");
    Check(xe::threading::Fiber::GetCurrentFiber() == main_fiber,
          "control returned to the adopted fiber");

    fiber_a->SwitchTo();
    Check(fiber_sequence == 124, "fiber resumes after nested switch");
    Check(xe::threading::Fiber::GetCurrentFiber() == main_fiber,
          "control returned to main after resume");

    fiber_a->SwitchTo();
    Check(fiber_a_finished, "fiber start routine ran to completion");
    Check(xe::threading::Fiber::GetCurrentFiber() == main_fiber,
          "returning fiber hands control back");
  }

  int restart_count = 0;
  auto restart_fiber =
      xe::threading::Fiber::Create({}, [&]() { ++restart_count; });
  if (restart_fiber) {
    restart_fiber->SwitchTo();
    Check(restart_count == 1, "fiber start routine runs once");
    restart_fiber->Restart();
    restart_fiber->SwitchTo();
    Check(restart_count == 2, "restarted fiber runs the routine again");
    restart_fiber.reset();
  }
  fiber_a.reset();
  fiber_b.reset();

  auto any_a = xe::threading::Event::CreateAutoResetEvent(false);
  auto any_b = xe::threading::Event::CreateAutoResetEvent(false);
  any_b->Set();
  xe::threading::WaitHandle* any_handles[] = {any_a.get(), any_b.get()};
  auto any_result = xe::threading::WaitAny(any_handles, 2, 1000ms);
  Check(any_result.first == xe::threading::WaitResult::kSuccess &&
            any_result.second == 1,
        "WaitAny picks index 1");

  any_a->Set();
  Check(xe::threading::WaitAll(any_handles, 2, 100ms) ==
            xe::threading::WaitResult::kTimeout,
        "WaitAll times out with only one signaled");
  Check(xe::threading::Wait(any_a.get(), 20ms) ==
            xe::threading::WaitResult::kSuccess,
        "timed-out WaitAll did not consume A");

  any_a->Set();
  any_b->Set();
  auto all_result = xe::threading::WaitAll(any_handles, 2, 1000ms);
  Check(all_result == xe::threading::WaitResult::kSuccess,
        "WaitAll success with both signaled");
  Check(xe::threading::Wait(any_a.get(), 20ms) ==
            xe::threading::WaitResult::kTimeout,
        "WaitAll consumed auto event A");
  Check(xe::threading::Wait(any_b.get(), 20ms) ==
            xe::threading::WaitResult::kTimeout,
        "WaitAll consumed auto event B");

  auto timer = xe::threading::Timer::CreateSynchronizationTimer();
  Check(timer->SetOnceAfter(xe::chrono::hundrednanoseconds(50 * 10000), nullptr),
        "timer set once");
  Check(xe::threading::Wait(timer.get(), 1000ms) ==
            xe::threading::WaitResult::kSuccess,
        "timer fired");
  Check(xe::threading::Wait(timer.get(), 50ms) ==
            xe::threading::WaitResult::kTimeout,
        "synchronization timer cleared after wait");

  auto repeating = xe::threading::Timer::CreateManualResetTimer();
  Check(repeating->SetRepeatingAfter(
            xe::chrono::hundrednanoseconds(20 * 10000), 20ms, nullptr),
        "repeating timer set");
  Check(xe::threading::Wait(repeating.get(), 1000ms) ==
            xe::threading::WaitResult::kSuccess,
        "repeating timer fired");
  repeating->Cancel();
  repeating.reset();
  timer.reset();

  Line("failures: %d", g_failures);
  if (g_file) {
    fclose(g_file);
  }
  return g_failures == 0 ? 0 : 1;
}
