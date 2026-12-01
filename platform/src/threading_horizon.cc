#include "xenia/base/threading.h"

#include <switch.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Horizon threading layer.
//
// One process-wide mutex + condition variable serializes wait-handle state and
// multi-waits. That is simpler than Edge's per-object POSIX design and is fine
// for a first correct implementation; if guest synchronization shows up as a
// bottleneck, split the lock per handle (tracked by the M2/M4 measurements).
//
// Semantics mirrored from threading_posix.cc: auto-reset events consume one
// signal, semaphores decrement on wait, mutants are recursive and owned by the
// thread, WaitAll consumes every handle, WaitAny consumes only the winner.
// PulseEvent for manual-reset events is approximated as Set (documented).

namespace xe {
namespace threading {
namespace {

Mutex g_mutex;
CondVar g_cond;

struct WaitStateInit {
  WaitStateInit() {
    mutexInit(&g_mutex);
    condvarInit(&g_cond);
  }
} g_wait_state_init;

uint64_t TicksToNs(uint64_t ticks) { return ticks * 1250ull / 24ull; }
uint64_t NowNs() { return TicksToNs(svcGetSystemTick()); }

uint32_t CurrentSystemId() {
  return static_cast<uint32_t>(threadGetCurHandle());
}

int ToHorizonPriority(int32_t priority) {
  if (priority == 0) {
    return 0x2C;
  }
  int value = 0x2C + (priority - ThreadPriority::kNormal);
  if (value < 28) {
    value = 28;
  }
  if (value > 59) {
    value = 59;
  }
  return value;
}

class HorizonWaitHandle {
 public:
  virtual bool SignalHandle() = 0;
  virtual bool ready_locked() const = 0;
  virtual void consume_locked() = 0;
  virtual void post_wait() {}
};

WaitResult WaitOne(HorizonWaitHandle* handle, uint64_t timeout_ns,
                   bool infinite) {
  uint64_t deadline = infinite ? 0 : NowNs() + timeout_ns;

  mutexLock(&g_mutex);
  while (!handle->ready_locked()) {
    if (!infinite) {
      const uint64_t now = NowNs();
      if (now >= deadline) {
        mutexUnlock(&g_mutex);
        return WaitResult::kTimeout;
      }
      if (R_FAILED(
              condvarWaitTimeout(&g_cond, &g_mutex, deadline - now))) {
        mutexUnlock(&g_mutex);
        return WaitResult::kTimeout;
      }
    } else {
      condvarWait(&g_cond, &g_mutex);
    }
  }
  handle->consume_locked();
  mutexUnlock(&g_mutex);
  handle->post_wait();
  return WaitResult::kSuccess;
}

std::pair<WaitResult, size_t> WaitMultipleImpl(
    const std::vector<HorizonWaitHandle*>& handles, bool wait_all,
    uint64_t timeout_ns, bool infinite) {
  if (handles.empty()) {
    return std::make_pair(WaitResult::kFailed, size_t{0});
  }

  std::vector<bool> duplicate(handles.size(), false);
  for (size_t i = 1; i < handles.size(); ++i) {
    for (size_t j = 0; j < i; ++j) {
      if (handles[i] == handles[j]) {
        duplicate[i] = true;
        break;
      }
    }
    if (wait_all && duplicate[i]) {
      return std::make_pair(WaitResult::kFailed, size_t{0});
    }
  }

  const uint64_t deadline = infinite ? 0 : NowNs() + timeout_ns;
  mutexLock(&g_mutex);
  for (;;) {
    if (wait_all) {
      bool all_ready = true;
      for (HorizonWaitHandle* handle : handles) {
        if (!handle->ready_locked()) {
          all_ready = false;
          break;
        }
      }
      if (all_ready) {
        for (HorizonWaitHandle* handle : handles) {
          handle->consume_locked();
        }
        mutexUnlock(&g_mutex);
        for (HorizonWaitHandle* handle : handles) {
          handle->post_wait();
        }
        return std::make_pair(WaitResult::kSuccess, size_t{0});
      }
    } else {
      for (size_t i = 0; i < handles.size(); ++i) {
        if (!duplicate[i] && handles[i]->ready_locked()) {
          handles[i]->consume_locked();
          mutexUnlock(&g_mutex);
          handles[i]->post_wait();
          return std::make_pair(WaitResult::kSuccess, i);
        }
      }
    }

    if (!infinite) {
      const uint64_t now = NowNs();
      if (now >= deadline) {
        mutexUnlock(&g_mutex);
        return std::make_pair(WaitResult::kTimeout, size_t{0});
      }
      if (R_FAILED(
              condvarWaitTimeout(&g_cond, &g_mutex, deadline - now))) {
        mutexUnlock(&g_mutex);
        return std::make_pair(WaitResult::kTimeout, size_t{0});
      }
    } else {
      condvarWait(&g_cond, &g_mutex);
    }
  }
}

class HorizonEvent final : public Event, public HorizonWaitHandle {
 public:
  HorizonEvent(bool manual_reset, bool initial_state)
      : manual_reset_(manual_reset), signaled_(initial_state) {}

  bool SignalHandle() override {
    mutexLock(&g_mutex);
    signaled_ = true;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
    return true;
  }

  void Set() { SignalHandle(); }

  void Reset() {
    mutexLock(&g_mutex);
    signaled_ = false;
    mutexUnlock(&g_mutex);
  }

  // Manual-reset pulse is approximated as Set; auto-reset behaves as Set and is
  // cleared by the first waiter.
  void Pulse() { Set(); }

  bool ready_locked() const override { return signaled_; }

  void consume_locked() override {
    if (!manual_reset_) {
      signaled_ = false;
    }
  }

  void* native_handle() const override { return nullptr; }

  EventInfo Query() override {
    EventInfo info{};
    info.type = manual_reset_ ? 1u : 0u;
    info.state = signaled_ ? 1u : 0u;
    return info;
  }

 private:
  const bool manual_reset_;
  bool signaled_;
};

class HorizonSemaphore final : public Semaphore, public HorizonWaitHandle {
 public:
  HorizonSemaphore(uint32_t initial_count, uint32_t maximum_count)
      : count_(initial_count), maximum_count_(maximum_count) {}

  bool SignalHandle() override { return Release(1, nullptr); }

  bool Release(int release_count, int* out_previous_count) override {
    if (release_count <= 0) {
      return false;
    }
    mutexLock(&g_mutex);
    const uint32_t next =
        count_ + static_cast<uint32_t>(release_count);
    if (next > maximum_count_) {
      mutexUnlock(&g_mutex);
      return false;
    }
    if (out_previous_count) {
      *out_previous_count = static_cast<int>(count_);
    }
    count_ = next;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
    return true;
  }

  bool ready_locked() const override { return count_ > 0; }

  void consume_locked() override { --count_; }

  void* native_handle() const override { return nullptr; }

 private:
  uint32_t count_;
  const uint32_t maximum_count_;
};

class HorizonMutant final : public Mutant, public HorizonWaitHandle {
 public:
  explicit HorizonMutant(bool initial_owner) {
    if (initial_owner) {
      owner_ = CurrentSystemId();
      count_ = 1;
    }
  }

  bool SignalHandle() override { return Release(); }

  bool Release() override {
    mutexLock(&g_mutex);
    if (owner_ != CurrentSystemId() || count_ == 0) {
      mutexUnlock(&g_mutex);
      return false;
    }
    --count_;
    if (count_ == 0) {
      condvarWakeAll(&g_cond);
    }
    mutexUnlock(&g_mutex);
    return true;
  }

  bool ready_locked() const override {
    return count_ == 0 || owner_ == CurrentSystemId();
  }

  void consume_locked() override {
    ++count_;
    owner_ = CurrentSystemId();
  }

  void* native_handle() const override { return nullptr; }

 private:
  uint32_t owner_ = 0;
  uint32_t count_ = 0;
};

thread_local class HorizonThread* g_current_thread = nullptr;

class HorizonThread final : public Thread, public HorizonWaitHandle {
 public:
  static std::unique_ptr<Thread> Create(Thread::CreationParameters params,
                                        std::function<void()> start_routine) {
    auto impl = std::unique_ptr<HorizonThread>(new HorizonThread());
    if (!impl->Start(params, std::move(start_routine))) {
      return nullptr;
    }
    return impl;
  }

  ~HorizonThread() override {
    if (started_ && !joined_) {
      threadWaitForExit(&thread_);
      joined_ = true;
    }
    if (created_) {
      threadClose(&thread_);
    }
  }

  static Thread* GetCurrentThread() { return g_current_thread; }

  static void Exit(int exit_code) {
    (void)exit_code;
    threadExit();
  }

  uint32_t system_id() const override { return system_id_; }

  void set_name(std::string name) override { name_ = std::move(name); }

  void set_priority(int32_t new_priority) override {
    if (created_) {
      svcSetThreadPriority(thread_.handle,
                           static_cast<u32>(ToHorizonPriority(new_priority)));
    }
  }

  void Resume() override {
    if (!started_ && created_) {
      threadStart(&thread_);
      started_ = true;
    }
  }

  bool SignalHandle() override { return true; }

  bool ready_locked() const override { return finished_; }

  void consume_locked() override {}

  void post_wait() override {
    if (started_ && !joined_) {
      threadWaitForExit(&thread_);
      joined_ = true;
    }
  }

  void* native_handle() const override {
    return reinterpret_cast<void*>(
        static_cast<uintptr_t>(thread_.handle));
  }

 private:
  HorizonThread() = default;

  static void Entry(void* arg) {
    auto* self = static_cast<HorizonThread*>(arg);
    g_current_thread = self;
    self->start_routine_();
    mutexLock(&g_mutex);
    self->finished_ = true;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
    g_current_thread = nullptr;
  }

  bool Start(Thread::CreationParameters params,
             std::function<void()> start_routine) {
    start_routine_ = std::move(start_routine);
    const int priority = ToHorizonPriority(params.initial_priority);
    const Result rc =
        threadCreate(&thread_, Entry, this, nullptr, params.stack_size,
                     priority, -2);
    if (R_FAILED(rc)) {
      return false;
    }
    created_ = true;
    system_id_ = static_cast<uint32_t>(thread_.handle);
    if (!params.create_suspended) {
      if (R_FAILED(threadStart(&thread_))) {
        threadClose(&thread_);
        created_ = false;
        return false;
      }
      started_ = true;
    }
    return true;
  }

  ::Thread thread_{};
  std::function<void()> start_routine_;
  bool created_ = false;
  bool started_ = false;
  bool joined_ = false;
  bool finished_ = false;
  uint32_t system_id_ = 0;
};

class HorizonTimer final : public Timer, public HorizonWaitHandle {
 public:
  explicit HorizonTimer(bool manual_reset) : manual_reset_(manual_reset) {
    worker_ = Thread::Create(
        Thread::CreationParameters{},
        [this]() { Worker(); });
  }

  ~HorizonTimer() override {
    mutexLock(&g_mutex);
    canceled_ = true;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
    worker_.reset();
  }

  bool SignalHandle() override {
    mutexLock(&g_mutex);
    signaled_ = true;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
    return true;
  }

  bool SetOnceAfter(xe::chrono::hundrednanoseconds rel_time,
                    std::function<void()> opt_callback) override {
    const int64_t ns = rel_time.count() * 100;
    Arm(NowNs() + static_cast<uint64_t>(ns < 0 ? 0 : ns), false, 0,
        std::move(opt_callback));
    return true;
  }

  bool SetOnceAt(Timer::WClock_::time_point due_time,
                 std::function<void()> opt_callback) override {
    return SetOnceAfter(
        std::chrono::duration_cast<xe::chrono::hundrednanoseconds>(
            due_time - Timer::WClock_::now()),
        std::move(opt_callback));
  }

  bool SetOnceAt(Timer::GClock_::time_point due_time,
                 std::function<void()> opt_callback) override {
    return SetOnceAfter(
        std::chrono::duration_cast<xe::chrono::hundrednanoseconds>(
            due_time - Timer::GClock_::now()),
        std::move(opt_callback));
  }

  bool SetRepeatingAfter(
      xe::chrono::hundrednanoseconds rel_time, std::chrono::milliseconds period,
      std::function<void()> opt_callback) override {
    const int64_t ns = rel_time.count() * 100;
    Arm(NowNs() + static_cast<uint64_t>(ns < 0 ? 0 : ns), true,
        static_cast<uint64_t>(period.count()) * 1000000ull,
        std::move(opt_callback));
    return true;
  }

  bool SetRepeatingAt(Timer::WClock_::time_point due_time,
                      std::chrono::milliseconds period,
                      std::function<void()> opt_callback) override {
    return SetRepeatingAfter(
        std::chrono::duration_cast<xe::chrono::hundrednanoseconds>(
            due_time - Timer::WClock_::now()),
        period, std::move(opt_callback));
  }

  bool SetRepeatingAt(Timer::GClock_::time_point due_time,
                      std::chrono::milliseconds period,
                      std::function<void()> opt_callback) override {
    return SetRepeatingAfter(
        std::chrono::duration_cast<xe::chrono::hundrednanoseconds>(
            due_time - Timer::GClock_::now()),
        period, std::move(opt_callback));
  }

  bool Cancel() override {
    mutexLock(&g_mutex);
    armed_ = false;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
    return true;
  }

  bool ready_locked() const override { return signaled_; }

  void consume_locked() override {
    if (!manual_reset_) {
      signaled_ = false;
    }
  }

  void* native_handle() const override { return nullptr; }

 private:
  void Arm(uint64_t due_ns, bool repeating, uint64_t period_ns,
           std::function<void()> callback) {
    mutexLock(&g_mutex);
    due_ns_ = due_ns;
    period_ns_ = period_ns;
    repeating_ = repeating;
    callback_ = std::move(callback);
    armed_ = true;
    canceled_ = false;
    signaled_ = false;
    condvarWakeAll(&g_cond);
    mutexUnlock(&g_mutex);
  }

  void Worker() {
    for (;;) {
      mutexLock(&g_mutex);
      while (!canceled_) {
        if (!armed_) {
          condvarWait(&g_cond, &g_mutex);
          continue;
        }
        const uint64_t now = NowNs();
        if (now >= due_ns_) {
          break;
        }
        condvarWaitTimeout(&g_cond, &g_mutex, due_ns_ - now);
      }
      if (canceled_) {
        mutexUnlock(&g_mutex);
        return;
      }

      signaled_ = true;
      condvarWakeAll(&g_cond);
      auto callback = callback_;
      if (repeating_ && period_ns_ != 0) {
        due_ns_ += period_ns_;
      } else {
        armed_ = false;
      }
      mutexUnlock(&g_mutex);

      if (callback) {
        callback();
      }
    }
  }

  const bool manual_reset_;
  std::unique_ptr<Thread> worker_;
  bool signaled_ = false;
  bool armed_ = false;
  bool repeating_ = false;
  bool canceled_ = false;
  uint64_t due_ns_ = 0;
  uint64_t period_ns_ = 0;
  std::function<void()> callback_;
};

}  // namespace

uint32_t current_thread_system_id() { return CurrentSystemId(); }

void set_name(const std::string_view name) {
  if (g_current_thread) {
    g_current_thread->set_name(std::string(name));
  }
}

void MaybeYield() { svcSleepThread(0); }

void SyncMemory() { asm volatile("dmb ish" ::: "memory"); }

void Sleep(std::chrono::microseconds duration) {
  NanoSleep(static_cast<int64_t>(duration.count()) * 1000);
}

void NanoSleep(int64_t ns) { svcSleepThread(ns); }

void PreciseSleep(std::chrono::nanoseconds duration) {
  NanoSleepPrecise(static_cast<int64_t>(duration.count()));
}

void NanoSleepPrecise(int64_t ns) { svcSleepThread(ns); }

TlsHandle AllocateTlsHandle() {
  const s32 slot = threadTlsAlloc(nullptr);
  return slot >= 0 ? static_cast<TlsHandle>(slot) : kInvalidTlsHandle;
}

bool FreeTlsHandle(TlsHandle handle) {
  if (handle == kInvalidTlsHandle) {
    return false;
  }
  threadTlsFree(static_cast<s32>(handle));
  return true;
}

uintptr_t GetTlsValue(TlsHandle handle) {
  if (handle == kInvalidTlsHandle) {
    return 0;
  }
  return reinterpret_cast<uintptr_t>(threadTlsGet(static_cast<s32>(handle)));
}

bool SetTlsValue(TlsHandle handle, uintptr_t value) {
  if (handle == kInvalidTlsHandle) {
    return false;
  }
  threadTlsSet(static_cast<s32>(handle), reinterpret_cast<void*>(value));
  return true;
}

WaitResult Wait(WaitHandle* wait_handle, std::chrono::milliseconds timeout) {
  auto* handle = dynamic_cast<HorizonWaitHandle*>(wait_handle);
  if (!handle) {
    return WaitResult::kFailed;
  }
  if (timeout == std::chrono::milliseconds::max()) {
    return WaitOne(handle, 0, true);
  }
  const int64_t ns = timeout.count() * 1000000;
  return WaitOne(handle, ns <= 0 ? 0 : static_cast<uint64_t>(ns), false);
}

WaitResult NanoWait(WaitHandle* wait_handle, int64_t ns) {
  auto* handle = dynamic_cast<HorizonWaitHandle*>(wait_handle);
  if (!handle) {
    return WaitResult::kFailed;
  }
  return WaitOne(handle, ns <= 0 ? 0 : static_cast<uint64_t>(ns), false);
}

WaitResult SignalAndWait(
    WaitHandle* wait_handle_to_signal, WaitHandle* wait_handle_to_wait_on,
    std::chrono::milliseconds timeout) {
  auto* to_signal = dynamic_cast<HorizonWaitHandle*>(wait_handle_to_signal);
  if (!to_signal || !to_signal->SignalHandle()) {
    return WaitResult::kFailed;
  }
  return Wait(wait_handle_to_wait_on, timeout);
}

std::pair<WaitResult, size_t> WaitMultiple(
    WaitHandle* wait_handles[], size_t wait_handle_count, bool wait_all,
    std::chrono::milliseconds timeout) {
  std::vector<HorizonWaitHandle*> handles;
  handles.reserve(wait_handle_count);
  for (size_t i = 0; i < wait_handle_count; ++i) {
    auto* handle = dynamic_cast<HorizonWaitHandle*>(wait_handles[i]);
    if (!handle) {
      return std::make_pair(WaitResult::kFailed, size_t{0});
    }
    handles.push_back(handle);
  }

  if (timeout == std::chrono::milliseconds::max()) {
    return WaitMultipleImpl(handles, wait_all, 0, true);
  }
  const int64_t ns = timeout.count() * 1000000;
  return WaitMultipleImpl(handles, wait_all,
                          ns <= 0 ? 0 : static_cast<uint64_t>(ns), false);
}

std::unique_ptr<Event> Event::CreateManualResetEvent(bool initial_state) {
  return std::unique_ptr<Event>(
      new HorizonEvent(true, initial_state));
}

std::unique_ptr<Event> Event::CreateAutoResetEvent(bool initial_state) {
  return std::unique_ptr<Event>(
      new HorizonEvent(false, initial_state));
}

std::unique_ptr<Semaphore> Semaphore::Create(int initial_count,
                                             int maximum_count) {
  return std::unique_ptr<Semaphore>(new HorizonSemaphore(
      static_cast<uint32_t>(initial_count),
      static_cast<uint32_t>(maximum_count)));
}

std::unique_ptr<Mutant> Mutant::Create(bool initial_owner) {
  return std::unique_ptr<Mutant>(new HorizonMutant(initial_owner));
}

std::unique_ptr<Timer> Timer::CreateManualResetTimer() {
  return std::unique_ptr<Timer>(new HorizonTimer(true));
}

std::unique_ptr<Timer> Timer::CreateSynchronizationTimer() {
  return std::unique_ptr<Timer>(new HorizonTimer(false));
}

std::unique_ptr<Thread> Thread::Create(Thread::CreationParameters params,
                                       std::function<void()> start_routine) {
  return HorizonThread::Create(params, std::move(start_routine));
}

Thread* Thread::GetCurrentThread() { return HorizonThread::GetCurrentThread(); }

void Thread::Exit(int exit_code) { HorizonThread::Exit(exit_code); }

}  // namespace threading
}  // namespace xe
