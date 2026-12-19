/* oj_except.h: Zero-cost RAII setjmp/longjmp exception bridge for OpenJazz under -fno-exceptions. */
#pragma once
#include <setjmp.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OJ_TRY_MAX 24
extern jmp_buf oj_jmp_stack[OJ_TRY_MAX];
extern int     oj_jmp_top;
extern int     oj_last_err;

void wup_jazz_fatal(const char *msg) __attribute__((noreturn));

#ifdef __cplusplus
}

struct OjTryGuard {
    bool popped;
    OjTryGuard() noexcept : popped(false) {}
    ~OjTryGuard() {
        if (!popped && oj_jmp_top > 0) --oj_jmp_top;
    }
};

#define OJ_THROW(val) do { \
    oj_last_err = (int)(val); \
    if (oj_jmp_top > 0) { longjmp(oj_jmp_stack[--oj_jmp_top], 1); } \
    wup_jazz_fatal("Erreur fatale OpenJazz"); \
} while (0)

#define OJ_RETHROW() OJ_THROW(oj_last_err)
#endif
