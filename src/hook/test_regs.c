/* Verify the register bridges in regs.asm using Open Watcom's 32-bit ABI.
 * The bridge has two parameters. Its caller can keep values in EBX/ECX
 * across the call, even though the nested game callee uses both registers. */
#include <stdint.h>
#include <stdio.h>
#include "owhook.h"

extern int32_t __watcall ow_regs9_neutral(const void *, ow_cb_args *);
extern int32_t __watcall ow_regs14_neutral(const void *, struct ow_cb_args10 *);

/* Verify all four register arguments and, for the callee-clean cases,
 * the order and offset of the first and last stack words. */
static int32_t __watcall plain(int32_t a, int32_t b, int32_t c, int32_t d)
{
    return a + 2 * b + 3 * c + 4 * d;
}

/* The blend trampoline reads one stack word, then returns with ret 4. */
static int32_t __watcall one_word(int32_t a, int32_t b, int32_t c,
                                  int32_t d, int32_t bits)
{
    return bits == 0x3EB33333 ? plain(a, b, c, d) : 0;
}

static int32_t __watcall narrow(int32_t a, int32_t b, int32_t c, int32_t d,
                                int32_t e, int32_t f, int32_t g, int32_t h,
                                int32_t i)
{
    return plain(a, b, c, d) + e + 2*f + 3*g + 4*h + 5*i;
}

static int32_t __watcall wide(int32_t a, int32_t b, int32_t c, int32_t d,
                              int32_t e, int32_t f, int32_t g, int32_t h,
                              int32_t i, int32_t j, int32_t k, int32_t l,
                              int32_t m, int32_t n)
{
    return narrow(a, b, c, d, e, f, g, h, i) + 6*j + 7*k + 8*l + 9*m + 10*n;
}

/* Keep the caller's stack pointer in EBP so a failed stack check can
 * still return a useful diagnostic. All successful fixture sums are positive. */
static int32_t probe(const void *bridge, void *args, const void *target);
#pragma aux probe = \
    "push ebp" \
    "mov ebp,esp" \
    "push eax" \
    "mov eax,ebx" \
    "mov ebx,12345678h" \
    "mov ecx,76543210h" \
    "call dword ptr [ebp-4]" \
    "add esp,4" \
    "cmp esp,ebp" \
    "je stack_ok" \
    "mov eax,-1" \
    "jmp done" \
    "stack_ok: cmp ebx,12345678h" \
    "je ebx_ok" \
    "mov eax,-2" \
    "jmp done" \
    "ebx_ok: cmp ecx,76543210h" \
    "je done" \
    "mov eax,-3" \
    "done: mov esp,ebp" \
    "pop ebp" \
    parm [eax] [edx] [ebx] value [eax] modify [ecx edx ebx];

static int check(const char *name, int32_t got, int32_t expected)
{
    if (got == expected) {
        printf("ok   %s\n", name);
        return 0;
    }
    printf("FAIL %s got %ld expected %ld (-1 ESP, -2 EBX, -3 ECX)\n",
           name, (long)got, (long)expected);
    return 1;
}

int main(void)
{
    ow_cb_args a = {1, 2, 3, 4, {1, 2, 3, 4, 5}};
    struct ow_cb_args10 b = {1, 2, 3, 4, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}};
    int failed = 0;
    failed += check("regs9 ret", probe(ow_regs9_neutral, &a, plain), 30);
    failed += check("regs9 ret 20", probe(ow_regs9_neutral, &a, narrow), 85);
    a.stack[0] = 0x3EB33333; /* 0.35f, pushed at 0x415157 */
    failed += check("regs9 ret 4", probe(ow_regs9_neutral, &a, one_word), 30);
    failed += check("regs14 ret", probe(ow_regs14_neutral, &b, plain), 30);
    failed += check("regs14 ret 20", probe(ow_regs14_neutral, &b, narrow), 85);
    failed += check("regs14 ret 40", probe(ow_regs14_neutral, &b, wide), 415);
    if (failed)
        return 1;
    puts("all cases passed");
    return 0;
}
