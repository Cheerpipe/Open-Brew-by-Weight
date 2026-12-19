/* Force-included by the thread-safety mode of scripts/static-tidy-idf only.
 * Turns the OBBW_ annotations on and makes a portMUX critical section a lock
 * the analysis can follow, so OBBW_GUARDED_BY(someMux) works on its data. The
 * firmware build never sees this file and keeps FreeRTOS's own macros. */
#pragma once
#define OBBW_THREAD_SAFETY_ANALYSIS 1
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

typedef spinlock_t ObbwCriticalSection __attribute__((capability("critical section")));
#define portMUX_TYPE ObbwCriticalSection

inline void obbwEnterCritical(ObbwCriticalSection *mux)
    __attribute__((acquire_capability(*mux), no_thread_safety_analysis)) {
  (void)mux;
}
inline void obbwExitCritical(ObbwCriticalSection *mux)
    __attribute__((release_capability(*mux), no_thread_safety_analysis)) {
  (void)mux;
}

#undef portENTER_CRITICAL
#undef portEXIT_CRITICAL
#undef portENTER_CRITICAL_ISR
#undef portEXIT_CRITICAL_ISR
#undef portENTER_CRITICAL_SAFE
#undef portEXIT_CRITICAL_SAFE
#define portENTER_CRITICAL(mux) obbwEnterCritical(mux)
#define portEXIT_CRITICAL(mux) obbwExitCritical(mux)
#define portENTER_CRITICAL_ISR(mux) obbwEnterCritical(mux)
#define portEXIT_CRITICAL_ISR(mux) obbwExitCritical(mux)
#define portENTER_CRITICAL_SAFE(mux) obbwEnterCritical(mux)
#define portEXIT_CRITICAL_SAFE(mux) obbwExitCritical(mux)
