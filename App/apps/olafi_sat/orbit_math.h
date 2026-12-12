/* Scalar operations used by the losehu near-Earth equations on Cortex-M0+. */
#pragma once
#include "orbit_program.h"
#include <stdint.h>

#define ORBIT_PI 3.14159265358979323846f
static float orbit_sqrt(float x)
{
    if (x <= 0) return 0;
    union { float f; uint32_t u; } v = { .f = x };
    v.u = (v.u >> 1) + 0x1fc00000u;
    float y = v.f;
    for (unsigned i = 0; i < 3; ++i) y = 0.5f * (y + x/y);
    return y;
}

static float orbit_sin(float x)
{
    x -= (int)(x / (2*ORBIT_PI)) * (2*ORBIT_PI);
    if (x > ORBIT_PI) x -= 2*ORBIT_PI;
    if (x < -ORBIT_PI) x += 2*ORBIT_PI;
    if (x > ORBIT_PI/2) x = ORBIT_PI-x;
    if (x < -ORBIT_PI/2) x = -ORBIT_PI-x;
    float z = x*x;
    return x*(1 + z*(-1.f/6 + z*(1.f/120 + z*(-1.f/5040 + z*(1.f/362880 - z/39916800)))));
}

static float orbit_atan2(float y, float x)
{
    float ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    if (ax == 0 && ay == 0) return 0;
    float t = ax < ay ? ax/ay : ay/ax, z = t*t;
    float a = t*(0.9998660f + z*(-0.3302995f + z*(0.1801410f + z*(-0.0851330f + z*0.0208351f))));
    if (ax < ay) a = ORBIT_PI/2-a;
    if (x < 0) a = ORBIT_PI-a;
    return y < 0 ? -a : a;
}

static float orbit_operation(uint8_t op, float a, float b)
{
    switch (op) {
    case 254: { union {float f; int32_t i;} u={.f=a}; return (float)u.i; }
    case 255: { union {float f; int32_t i;} u={.i=(int32_t)a}; return u.f; }
    case OP_ADD: return a+b;
    case OP_SUB: return a-b;
    case OP_MUL: return a*b;
    case OP_DIV: return a/b;
    case OP_LT: return a<b;
    case OP_GE: return a>=b;
    case OP_LE: return a<=b;
    case OP_EQ: return a==b;
    case OP_AND: return a!=0 && b!=0;
    case OP_NEG: return -a;
    case OP_SQUARE: return a*a;
    case OP_CUBE: return a*a*a;
    case OP_FOURTH: { float q=a*a; return q*q; }
    case OP_FIFTH: { float q=a*a; return q*q*a; }
    case OP_SEVENTH: { float q=a*a; return q*q*q*a; }
    case OP_EIGHTH: { float q=a*a; q*=q; return q*q; }
    case OP_THREE_HALVES: return a*orbit_sqrt(a);
    case OP_TWO_THIRDS: {
        /* k_e / mean motion is in [0.8, 2.7] for low-Earth satellites. */
        float c=1;
        for (unsigned i=0;i<6;++i) c=(2*c+a/(c*c))/3;
        return c*c;
    }
    case OP_NEG_SEVEN_HALVES: return 1/(a*a*a*orbit_sqrt(a));
    case OP_RAD: return a*(ORBIT_PI/180);
    case OP_SIN: return orbit_sin(a);
    case OP_COS: return orbit_sin(a+ORBIT_PI/2);
    case OP_SQRT: return orbit_sqrt(a);
    case OP_ATAN2: return orbit_atan2(a,b);
    case OP_ABS: return __builtin_fabsf(a);
    case OP_FMOD: return a-(int)(a/b)*b;
    default: return 0;
    }
}
