/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef UNIT_TEST_CHECK_H
#define UNIT_TEST_CHECK_H
#include "hid.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static unsigned long checks;
#define CHECK(x) do {++checks; if (!(x)) { \
    fprintf(stderr,"Falha %s:%d em %s. %s\n",__FILE__,__LINE__,__func__,#x); exit(1); \
} } while(0)
#define NEAR(a,b,e) CHECK(isfinite(a) && fabs((double)(a)-(double)(b))<=(e))
static inline void word16(uint8_t *d,int value)
{
    uint16_t v=value;
    d[0]=(uint8_t)v;
    d[1]=(uint8_t)(v>>8);
}
static inline void word32(uint8_t *d,uint32_t value)
{
    word16(d,value&65535);
    word16(d+2,value>>16);
}
static inline uint32_t next32(uint32_t *state)
{
    uint32_t x=*state;
    x ^= x<<13;
    x ^= x>>17;
    x ^= x<<5;
    return *state=x;
}
#endif
