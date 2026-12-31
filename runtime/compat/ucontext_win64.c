/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * compat/ucontext.h for Windows x64. Its calling convention preserves rbx,
 * rbp, rdi, rsi, r12-r15, rsp and xmm6-xmm15 (and the control bits of MXCSR
 * and the x87 control word). A switch also swaps the thread block's stack
 * bounds (gs:8, gs:16) and deallocation base (gs:0x1478): Windows checks
 * them when it handles an exception.
 *
 * regs[]: as ucontext_x86_64.c's 0-8, then 9 rdi, 10 rsi, 11 StackBase,
 * 12 StackLimit, 13 DeallocationStack, 14-33 xmm6-xmm15.
 */
#if defined(CT_COMPAT_UCONTEXT) && defined(__x86_64__) && defined(_WIN32)

#include "ucontext.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

__attribute__((noreturn, used)) void ct_compat_uc_returned(void)
{
    fputs("ct: a makecontext coroutine returned with no uc_link\n", stderr);
    fflush(stderr);
    abort();
}
void ct_compat_uc_trampoline(void);

#define CT_UC_SAVE \
    "movq %rbx, 0(%rcx)\n\t" \
    "movq %rbp, 8(%rcx)\n\t" \
    "movq %r12, 16(%rcx)\n\t" \
    "movq %r13, 24(%rcx)\n\t" \
    "movq %r14, 32(%rcx)\n\t" \
    "movq %r15, 40(%rcx)\n\t" \
    "movq %rdi, 72(%rcx)\n\t" \
    "movq %rsi, 80(%rcx)\n\t" \
    "leaq 8(%rsp), %rax\n\t" \
    "movq %rax, 48(%rcx)\n\t" \
    "movq (%rsp), %rax\n\t" \
    "movq %rax, 56(%rcx)\n\t" \
    "stmxcsr 64(%rcx)\n\t" \
    "fnstcw 68(%rcx)\n\t" \
    "movq %gs:0x8, %rax\n\t" \
    "movq %rax, 88(%rcx)\n\t" \
    "movq %gs:0x10, %rax\n\t" \
    "movq %rax, 96(%rcx)\n\t" \
    "movq %gs:0x1478, %rax\n\t" \
    "movq %rax, 104(%rcx)\n\t" \
    "movups %xmm6, 112(%rcx)\n\t" \
    "movups %xmm7, 128(%rcx)\n\t" \
    "movups %xmm8, 144(%rcx)\n\t" \
    "movups %xmm9, 160(%rcx)\n\t" \
    "movups %xmm10, 176(%rcx)\n\t" \
    "movups %xmm11, 192(%rcx)\n\t" \
    "movups %xmm12, 208(%rcx)\n\t" \
    "movups %xmm13, 224(%rcx)\n\t" \
    "movups %xmm14, 240(%rcx)\n\t" \
    "movups %xmm15, 256(%rcx)\n\t"
#define CT_UC_LOAD(r) \
    "movq 88(" r "), %rax\n\t" \
    "movq %rax, %gs:0x8\n\t" \
    "movq 96(" r "), %rax\n\t" \
    "movq %rax, %gs:0x10\n\t" \
    "movq 104(" r "), %rax\n\t" \
    "movq %rax, %gs:0x1478\n\t" \
    "movups 112(" r "), %xmm6\n\t" \
    "movups 128(" r "), %xmm7\n\t" \
    "movups 144(" r "), %xmm8\n\t" \
    "movups 160(" r "), %xmm9\n\t" \
    "movups 176(" r "), %xmm10\n\t" \
    "movups 192(" r "), %xmm11\n\t" \
    "movups 208(" r "), %xmm12\n\t" \
    "movups 224(" r "), %xmm13\n\t" \
    "movups 240(" r "), %xmm14\n\t" \
    "movups 256(" r "), %xmm15\n\t" \
    "movq 0(" r "), %rbx\n\t" \
    "movq 8(" r "), %rbp\n\t" \
    "movq 16(" r "), %r12\n\t" \
    "movq 24(" r "), %r13\n\t" \
    "movq 32(" r "), %r14\n\t" \
    "movq 40(" r "), %r15\n\t" \
    "movq 72(" r "), %rdi\n\t" \
    "movq 80(" r "), %rsi\n\t" \
    "ldmxcsr 64(" r ")\n\t" \
    "fldcw 68(" r ")\n\t" \
    "movq 48(" r "), %rsp\n\t" \
    "xorl %eax, %eax\n\t" \
    "jmpq *56(" r ")\n\t"

__asm__(
    ".text\n\t"
    ".p2align 4\n\t"
    ".globl ct_compat_getcontext\n"
    "ct_compat_getcontext:\n\t"
    CT_UC_SAVE
    "xorl %eax, %eax\n\t"
    "ret\n\t"
    ".p2align 4\n\t"
    ".globl ct_compat_swapcontext\n"
    "ct_compat_swapcontext:\n\t"
    CT_UC_SAVE
    CT_UC_LOAD("%rdx")
    ".p2align 4\n\t"
    ".globl ct_compat_setcontext\n"
    "ct_compat_setcontext:\n"
    ".Lct_uc_set:\n\t"
    CT_UC_LOAD("%rcx")
    /* rsp is 16-byte aligned with 32 bytes of home space above it. */
    ".p2align 4\n\t"
    ".globl ct_compat_uc_trampoline\n"
    "ct_compat_uc_trampoline:\n\t"
    "callq *%rbx\n\t"
    "movq %r12, %rcx\n\t"
    "testq %rcx, %rcx\n\t"
    "jnz .Lct_uc_set\n\t"
    "callq ct_compat_uc_returned\n\t"
    "ud2\n\t");

void ct_compat_makecontext(ct_ucontext_t *ucp, void (*fn)(void), int argc, ...)
{
    if (argc != 0) {
        fprintf(stderr, "ct: makecontext with %d arguments (only 0 supported)\n", argc);
        abort();
    }
    uintptr_t low = (uintptr_t)ucp->uc_stack.ss_sp;
    uintptr_t top = (low + ucp->uc_stack.ss_size) & ~(uintptr_t)15;
    ucp->regs[0] = (uint64_t)(uintptr_t)fn;            /* rbx */
    ucp->regs[1] = 0;                                  /* rbp */
    ucp->regs[2] = (uint64_t)(uintptr_t)ucp->uc_link;  /* r12 */
    ucp->regs[6] = (uint64_t)(top - 32);               /* rsp, home space */
    ucp->regs[7] = (uint64_t)(uintptr_t)ct_compat_uc_trampoline;
    ucp->regs[11] = (uint64_t)top;
    ucp->regs[12] = ucp->regs[13] = (uint64_t)low;
}

#else
typedef int ct_compat_ucontext_not_win64;
#endif
