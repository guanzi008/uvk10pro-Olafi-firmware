/* Differential checks of the four binary32 helpers against native hardware. */
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

uint32_t __aeabi_fadd(uint32_t, uint32_t);
uint32_t __aeabi_fsub(uint32_t, uint32_t);
uint32_t __aeabi_fmul(uint32_t, uint32_t);
uint32_t __aeabi_fdiv(uint32_t, uint32_t);

typedef union {uint32_t bits; float value;} word;

static int nan_bits(uint32_t x)
{
    return (x & 0x7fffffffu) > 0x7f800000u;
}

static void check(uint32_t x, uint32_t y)
{
    word a = {.bits=x}, b = {.bits=y};
    const word native[] = {{.value=a.value+b.value}, {.value=a.value-b.value},
                           {.value=a.value*b.value}, {.value=a.value/b.value}};
    const uint32_t actual[] = {__aeabi_fadd(x,y), __aeabi_fsub(x,y),
                               __aeabi_fmul(x,y), __aeabi_fdiv(x,y)};
    for (size_t i=0; i < 4; ++i)
        assert(actual[i] == native[i].bits || (nan_bits(actual[i]) && nan_bits(native[i].bits)));
}

static uint32_t random_word(void)
{
    static uint32_t state = 0x1367b45au;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

int main(void)
{
    static const uint32_t edges[] = {0,1,2,3,0x3fffff,0x7ffffe,0x7fffff,0x800000,
        0x800001,0x33800000,0x3f7fffff,0x3f800000,0x3f800001,0x3f800002,
        0x7f7ffffe,0x7f7fffff,0x7f800000,0x7f800001,0x7fc00000};
    for (size_t i=0; i<sizeof(edges)/sizeof(*edges); ++i)
        for (size_t j=0; j<sizeof(edges)/sizeof(*edges); ++j)
            for (unsigned signs=0; signs<4; ++signs)
                check(edges[i] | ((signs & 1u) << 31), edges[j] | ((signs >> 1) << 31));
    for (unsigned i=0; i<1000000; ++i) {
        uint32_t a=random_word(), b=random_word();
        check(a,b);
    }
    puts("binary32 matched native add/sub/mul/div for 1,001,444 operand pairs");
}
