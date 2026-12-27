# preemptive RTOS kernel

A small preemptive real-time kernel for the STM32F302R8 (Arm Cortex-M4), written from
scratch: no HAL, no CubeMX, no FreeRTOS.

It lets a microcontroller run several independent tasks on one CPU. Each task is written as
its own endless loop with its own stack, and the kernel switches between them on a timer.
The tasks don't have to cooperate or know about each other.

**Current state:** the context switch works on real hardware, with exactly two tasks. There
is no scheduler, blocking or locking yet, so it isn't ready for use in a real project. You
can already build it, run it and follow how it works.

- [Why this exists](#why-this-exists)
- [Scope](#scope)
- [Where it is now](#where-it-is-now)
- [What comes next](#what-comes-next)
- [Before the first release](#before-the-first-release)
- [Try the demo](#try-the-demo)
- [Using the kernel](#using-the-kernel)
- [API reference](#api-reference)
- [Repository guide](#repository-guide)

---

## Why this exists

This is a learning project. The aim is to understand how an RTOS works by building the parts
that are usually taken for granted: the startup code, the context switch, the scheduler and
the synchronization primitives. The finished kernel is then measured on hardware, so its
timing claims are numbers rather than guesses.

It is also designed as a library. The kernel has one public header, one settings file, and
no dependency on the demo's drivers, so it can be dropped into another project.

---

## Scope

**Planned for the finished kernel**

- Fixed-priority preemptive scheduling
- Task delays that block instead of wasting CPU time
- Four synchronization tools: critical sections, a counting semaphore, a mutex with priority
  inheritance, and message queues
- Stack overflow detection and readable fault reports
- Static memory only: the kernel never calls `malloc`
- Published timing measurements

**Not planned**

- Being a general-purpose RTOS or a FreeRTOS replacement
- A HAL or driver library. The GPIO and UART code here exists for the demo.
- Support for other chip families. Only the STM32F302R8 is tested.

A correct kernel with few features and measured timing is the goal, rather than a long list
of half-tested ones.

---

## Where it is now

*Last updated 2026-12-26.*

| Works today | Not there yet |
|---|---|
| Two tasks, each with its own 512-byte stack | More than two tasks |
| Automatic switching every 500 ms, driven by a timer | A scheduler, or task priorities |
| An interrupted task resumes with its registers and local variables intact | Blocking delays: a waiting task still uses CPU time |
| 1 kHz tick count | Locks, semaphores or queues |
| Common mistakes stop at a breakpoint instead of failing silently | Stack overflow detection |

The switching, the saved registers and the tick were all tested on the board. The method and
results are in the [Phase 2 notes](docs/phase-2-notes.md).

The kernel itself takes about 0.6 KB of flash and 1 KB of RAM (unoptimized build). Nearly
all of that RAM is the two task stacks.

---

## What comes next

| Phase | What it adds | Estimate | Status |
|---|---|---|---|
| 0 | Toolchain, startup code, linker script, serial output | | ✅ done 2026-09-01 |
| 1 | 1 kHz tick, tick-based delay, GPIO driver | | ✅ done 2026-09-10 |
| 2 | The context switch between two tasks | | ✅ done 2026-12-25 |
| – | Raise the clock from 8 to 64 MHz | | ✅ done 2026-12-26 |
| 3 | Task control blocks and a round-robin scheduler | 1 week | ← **next** |
| 4 | Task states, blocking delays, priorities, voluntary yield | 1–2 weeks | |
| 5 | Critical sections, semaphore, mutex with priority inheritance | 1–2 weeks | |
| 6 | Message queues with timeouts, usable from interrupts | 1 week | |
| 7 | Stack overflow detection, fault decoding, asserts | 1 week | |
| 8 | Timing measurements and a full demo application | 1–2 weeks | |

**Predicted finish: mid-February to early March 2027.** That is 7–10 weeks of steady
part-time work from the end of December 2026. The estimates are for time spent working, so
a break moves the date: there was one of about three months between Phases 1 and 2.

Phase 8 will publish the context switch time, the worst-case interrupt latency, the cost of
the tick, and the RAM used per task. **None of these have been measured yet.**

---

## Before the first release

Things to settle before this is offered for others to use. The list grows as the kernel does.

- [ ] Choose a license. Until then, there is no permission to reuse the code.
- [ ] Decide on version numbers, and tag the first release
- [ ] Move the stack size and switch period into `m_kernel_config.h`, or document why not
- [ ] Run the README example on the board (so far it has only been compiled)
- [ ] Publish the Phase 8 measurements

---

## Try the demo

You need a **NUCLEO-F302R8** board and a USB cable, plus `arm-none-eabi-gcc`, GNU Make and
OpenOCD on your PATH. The Makefile assumes Windows. Exact versions are in the
[development guide](docs/development.md).

```
make
make flash
```

Then open the board's virtual COM port at 115200 baud, 8N1. After a short boot message, one
task blinks the green LED and sends `A`, while the other sends `B`. Expect about ten `B`s
for every `A`. The kernel switches between the two every 500 ms.

The demo is in [src/main.c](src/main.c).

---

## Using the kernel

> **Early API.** There are no releases yet, and names and behaviour can still change. This
> section describes only what works today, and grows as each phase is finished.

### What your project needs

- An STM32F302R8, GCC (`arm-none-eabi-gcc`), and C11 with GNU extensions (`-std=gnu11`).
- The CMSIS headers, with `STM32F302x8` defined.
- `-mfloat-abi=soft`. The kernel doesn't save floating-point registers yet.
- A vector table that uses the standard CMSIS names `SVC_Handler`, `PendSV_Handler` and
  `SysTick_Handler`. The one in [src/startup.s](src/startup.s) does.

### 1. Add the kernel files

Copy these from `src/` and add `m_port.c` to your build:

| File | Purpose |
|---|---|
| `m_kernel.h` | The public API, and the only kernel header your code includes |
| `m_port.c` | The kernel itself |
| `m_port.h` | Internal. Don't include it. |

### 2. Write your settings file

Create `m_kernel_config.h` somewhere on your include path. The name must match exactly.

```c
#pragma once

#define M_CORE_CLOCK_HZ 8000000U  // the speed your CPU really runs at
#define M_TICK_RATE_HZ  1000U     // ticks per second
```

The kernel doesn't set up the clock. `M_CORE_CLOCK_HZ` has to match what your own startup
code configured, or every time will be wrong. 8 MHz is what this chip runs at after a reset.
The demo raises it to 64 MHz in `src/clock.c`.

### 3. Create two tasks and start

```c
#include "m_kernel.h"

static volatile uint32_t fast_count;
static volatile uint32_t slow_count;

// Counts as fast as it can.
static void fast_task(void) {
    for (;;) {
        fast_count++;
    }
}

// Counts once per second.
static void slow_task(void) {
    uint32_t last = m_kernel_get_tick_count();
    for (;;) {
        if (m_kernel_get_tick_count() - last >= M_MS_TO_TICKS(1000)) {
            last += M_MS_TO_TICKS(1000);
            slow_count++;
        }
    }
}

int main(void) {
    // Set up clocks and peripherals here, before starting the kernel.
    m_task_create(fast_task);
    m_task_create(slow_task);
    m_kernel_start();  // never returns
}
```

Neither task ever gives up the CPU, yet both counters keep rising. That is preemption.

### Rules to know

- **A task must never return.** Write it as an endless loop.
- **Create exactly two tasks**, both before `m_kernel_start()`.
- **Don't give tasks pointers to `main`'s local variables.** Starting the kernel discards
  `main`'s stack. Use `static` or global variables.
- **Keep stack use small.** Each task has 512 bytes, 64 of which are needed to save its
  registers. Nothing detects an overflow yet, so avoid `printf` and large local arrays in
  tasks.
- **Shared data isn't protected.** A switch can happen in the middle of `x++`. Until locks
  exist, let only one task write to each shared variable.
- **The kernel owns SysTick, SVC and PendSV.** Defining any of those handlers yourself gives
  a `multiple definition` link error.
- **Don't start the kernel with interrupts disabled.** It causes a HardFault.

### When something is wrong

Mistakes the kernel can detect stop at a breakpoint, so a debugger shows where it happened.
With no debugger attached, the chip ends up in its HardFault handler instead.

| What you see | Likely cause |
|---|---|
| Stops in `m_task_create` | A `NULL` function, a third task, or the kernel is already running |
| Stops in `m_kernel_start` | Fewer than two tasks were created |
| Stops in `m_trap_function` | A task returned |
| Link error: `multiple definition` of a handler | Your code also defines one of the kernel's handlers |
| Build error: `must be divisible by M_TICK_RATE_HZ` | The clock speed isn't an exact multiple of the tick rate |

---

## API reference

Everything here comes from `m_kernel.h`. Public names start with `m_` or `M_`.

| Name | Purpose | Call from |
|---|---|---|
| [`m_task_create`](#m_task_create) | Register a task | `main`, before start |
| [`m_kernel_start`](#m_kernel_start) | Start running tasks | `main`, once |
| [`m_kernel_get_tick_count`](#m_kernel_get_tick_count) | Read the time in ticks | Anywhere |
| [`m_kernel_is_running`](#m_kernel_is_running) | Check whether the kernel has started | Anywhere |
| [`M_MS_TO_TICKS`, `M_TICKS_TO_MS`](#time-conversion) | Convert between milliseconds and ticks | Anywhere |

### `m_task_create`

```c
void m_task_create(void (*task_function)(void));
```

Registers a function as a task and prepares its stack. The task doesn't run until
`m_kernel_start()`. The first task created is the first to run.

Stops at a breakpoint if `task_function` is `NULL`, if two tasks already exist, or if the
kernel is already running.

### `m_kernel_start`

```c
void m_kernel_start(void);
```

Starts the tick and runs the first task. It never returns. After this, only tasks and
interrupt handlers run, and the kernel switches tasks every 500 ticks.

Stops at a breakpoint unless exactly two tasks have been created.

### `m_kernel_get_tick_count`

```c
uint32_t m_kernel_get_tick_count(void);
```

Returns the number of ticks since the kernel started, or 0 before that.

The count wraps back to 0 after about 49.7 days at 1000 ticks per second. To measure time
safely across the wrap, subtract and compare: `now - start >= wait`. Don't calculate an end
time and compare against that.

### `m_kernel_is_running`

```c
bool m_kernel_is_running(void);
```

Returns `false` until `m_kernel_start()` launches the first task, and `true` from then on.
The kernel can't be stopped once it is running.

### Time conversion

```c
M_MS_TO_TICKS(ms)
M_TICKS_TO_MS(ticks)
```

The kernel measures time in ticks. Use these to convert, so your code still works if the
tick rate changes.

- `M_MS_TO_TICKS` rounds **up**, so a wait is never shorter than you asked for.
- `M_TICKS_TO_MS` rounds **down**, so a measurement is never overstated.
- Both use 32-bit arithmetic. At 1000 ticks per second, keep values under about 4.29
  million (71 minutes), or the result overflows with no warning.

### Settings

Set in your `m_kernel_config.h`:

| Setting | Meaning | Limits, checked at build time |
|---|---|---|
| `M_CORE_CLOCK_HZ` | CPU clock speed in Hz | Must be an exact multiple of `M_TICK_RATE_HZ` |
| `M_TICK_RATE_HZ` | Ticks per second | Clock ÷ tick rate must be between 2 and 16,777,216 |

The number of tasks (2), the stack size (512 bytes) and the switch period (500 ticks) are
fixed inside `m_port.c` for now.

### Planned additions

| Phase | Addition |
|---|---|
| 3 | A scheduler that isn't limited to two tasks |
| 4 | `m_task_delay` (a delay that blocks), priorities, voluntary yield |
| 5 | Critical sections, semaphore, mutex |
| 6 | Message queues |

The demo waits with `delay_ticks()` from `src/delay.c`. That is a temporary helper rather
than part of the kernel API, and `m_task_delay` will replace it.

---

## Repository guide

| Path | Contents |
|---|---|
| `src/m_*` | The kernel |
| `src/main.c` | The demo application |
| `src/gpio.*`, `uart.*`, `delay.*`, `clock.*` | Small drivers and helpers for the demo |
| `src/startup.s`, `linker.ld` | Startup code, vector table and memory layout |
| `cmsis/` | Register definition headers from Arm and ST |
| [docs/development.md](docs/development.md) | Board details, toolchain, debugging, STM32F3 pitfalls, reference manuals |
| [docs/phase-0-1-notes.md](docs/phase-0-1-notes.md) | How bring-up went, and the problems found |
| [docs/phase-2-notes.md](docs/phase-2-notes.md) | How the context switch works, why it is built that way, and how it was tested |
| [CLAUDE.md](CLAUDE.md) | Working notes for the next phase |
