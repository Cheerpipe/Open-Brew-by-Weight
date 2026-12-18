/* Force-included by scripts/static-tidy-idf for esp-clang only. picolibc
 * spells __noreturn as [[noreturn]] in C++ and pthread.h places it after the
 * declarator, which GCC accepts and clang rejects; the GNU attribute is valid
 * in both positions. The firmware build never sees this file. */
#include <sys/cdefs.h>
#undef __noreturn
#define __noreturn __attribute__((__noreturn__))
