#pragma once
/* Teste no PC: do cabeçalho do FreeBSD, só o que remote_call.cpp usa. */
#include <stdint.h>
struct ptrace_lwpinfo { int32_t pl_lwpid; int pl_event, pl_flags; };
