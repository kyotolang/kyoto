// One freestanding object is shipped per target. The private modules share
// internal linkage so only the Kyoto ABI needs external symbols.
#include "platform.h"
#include "collector.h"
#include "pages.inc"

#ifndef KYOTO_GC_BACKEND
#define KYOTO_GC_BACKEND "collectors/mark_sweep.inc"
#endif
#include KYOTO_GC_BACKEND
#include "state.h"
#include "threads.inc"
#include "io.inc"
#include "gc.inc"
#include "memory.inc"
#include "frames.inc"
#include "scheduler.inc"
#include "synchronization.inc"
#include "numbers.inc"
#include "strings.inc"
#include "panic.inc"
#include "testing.inc"
