#pragma once

// Snapshot payloads are ordinary C++ objects.  They must be protected by a
// real task-level synchronization primitive; sequence counters and memory
// barriers alone do not make concurrent struct copies race-free.

#if defined(OPEN_BREW_BY_WEIGHT_HOST_TEST) || \
    defined(OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST)
#define OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST 1
#include <mutex>
#else
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#endif

// Clang thread-safety annotations: the compiler rejects an access that breaks
// them (see docs/STATIC_ANALYSIS.md). Every build sees nothing.
#if defined(OBBW_THREAD_SAFETY_ANALYSIS)
#define OBBW_THREAD_ANNOTATION(x) __attribute__((x))
#else
#define OBBW_THREAD_ANNOTATION(x)
#endif
// Data that may be touched only while holding the mutex.
#define OBBW_GUARDED_BY(mutex) OBBW_THREAD_ANNOTATION(guarded_by(mutex))
// A function its caller runs with the mutex held, like every *Locked helper.
#define OBBW_REQUIRES(...) OBBW_THREAD_ANNOTATION(requires_capability(__VA_ARGS__))
// A function that takes or releases the mutex for its caller.
#define OBBW_ACQUIRE(...) OBBW_THREAD_ANNOTATION(acquire_capability(__VA_ARGS__))
#define OBBW_RELEASE(...) OBBW_THREAD_ANNOTATION(release_capability(__VA_ARGS__))
#define OBBW_TRY_ACQUIRE(...) OBBW_THREAD_ANNOTATION(try_acquire_capability(__VA_ARGS__))

namespace openbrewbyweight {

class OBBW_THREAD_ANNOTATION(capability("mutex")) TaskMutex {
 public:
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
  // Per-thread observer for production-path lock-order/count assertions.
  inline static thread_local void (*hostObserver)(const TaskMutex *, bool) = nullptr;
#endif
  TaskMutex() {
#if !defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    handle_ = xSemaphoreCreateMutexStatic(&storage_);
    configASSERT(handle_ != nullptr);
#endif
  }

  TaskMutex(const TaskMutex &) = delete;
  TaskMutex &operator=(const TaskMutex &) = delete;

  void lock() OBBW_ACQUIRE() {
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    mutex_.lock();
    if (hostObserver != nullptr) hostObserver(this, true);
#else
    lock_();
#endif
  }

  // Non-blocking acquire for owners that must never wait behind the holder.
  bool tryLock() OBBW_TRY_ACQUIRE(true) {
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    if (!mutex_.try_lock()) return false;
    if (hostObserver != nullptr) hostObserver(this, true);
    return true;
#else
    return tryLock_();
#endif
  }

  void unlock() OBBW_RELEASE() {
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    if (hostObserver != nullptr) hostObserver(this, false);
    mutex_.unlock();
#else
    unlock_();
#endif
  }

  // Longest-hold attribution since resetLongestHold(), valid only while the
  // caller holds the mutex (see the out-of-line unlock in
  // OpenBrewByWeightTaskMutex.cpp). Host builds carry no kernel task names.
  const char *longestHoldOwnerName() const {
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    return "host";
#else
    return longestOwner_;
#endif
  }
  uint32_t longestHoldUs() const {
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    return 0;
#else
    return longestHoldUs_;
#endif
  }
  void resetLongestHold() {
#if !defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
    longestHoldUs_ = 0;
#endif
  }

 private:
#if defined(OPEN_BREW_BY_WEIGHT_TASK_MUTEX_HOST)
  std::mutex mutex_;
#else
  // Out-of-line: with the telemetry inside, inlining these at every
  // TaskLockGuard site costs ~25 KB of flash.
  void lock_();
  bool tryLock_();
  void unlock_();
  StaticSemaphore_t storage_ = {};
  SemaphoreHandle_t handle_ = nullptr;
  uint32_t ownedSinceUs_ = 0;
  uint32_t longestHoldUs_ = 0;
  char longestOwner_[16] = {};
#endif
};

// Lets the one task that writes the guarded data read it without the lock:
// nobody else can change it meanwhile. Writes still need the lock. The
// analysis cannot check which task calls this.
inline void assertSoleWriter([[maybe_unused]] const TaskMutex &mutex)
    OBBW_THREAD_ANNOTATION(assert_shared_capability(mutex)) {}

class OBBW_THREAD_ANNOTATION(scoped_lockable) TaskLockGuard {
 public:
  explicit TaskLockGuard(TaskMutex &mutex) OBBW_ACQUIRE(mutex) : mutex_(mutex) {
    mutex_.lock();
  }
  ~TaskLockGuard() OBBW_RELEASE() {
    if (locked_) {
      mutex_.unlock();
    }
  }

  void unlock() OBBW_RELEASE() {
    if (locked_) {
      mutex_.unlock();
      locked_ = false;
    }
  }

  TaskLockGuard(const TaskLockGuard &) = delete;
  TaskLockGuard &operator=(const TaskLockGuard &) = delete;

 private:
  TaskMutex &mutex_;
  bool locked_ = true;
};

}  // namespace openbrewbyweight
