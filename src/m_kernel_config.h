#pragma once
#include "clock.h"

#define M_CORE_CLOCK_HZ HCLK_HZ
#define M_TICK_RATE_HZ 1000U

#define M_MAX_TASKS 4U

#define M_TIME_SLICE_TICKS 10U // Number of ticks each task gets before yielding to the next task in round-robin scheduling