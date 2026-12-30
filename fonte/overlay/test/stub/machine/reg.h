#pragma once
#include <stdint.h>
typedef int32_t lwpid_t; /* FreeBSD's thread id: Linux does not have it */
struct reg { uint64_t r[24]; };
struct fpreg { uint64_t r[64]; };
