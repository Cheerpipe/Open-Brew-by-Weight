#pragma once

// The thread-safety annotations the Bluetooth components use. They cannot
// include src/OpenBrewByWeightTaskMutex.h, so these lines repeat it: keep them
// identical, or a unit that includes both stops compiling.
#if defined(OBBW_THREAD_SAFETY_ANALYSIS)
#define OBBW_THREAD_ANNOTATION(x) __attribute__((x))
#else
#define OBBW_THREAD_ANNOTATION(x)
#endif
#define OBBW_GUARDED_BY(mutex) OBBW_THREAD_ANNOTATION(guarded_by(mutex))
#define OBBW_REQUIRES(...) OBBW_THREAD_ANNOTATION(requires_capability(__VA_ARGS__))
