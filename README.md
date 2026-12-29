# preemptive RTOS kernel

A small preemptive real-time kernel for the STM32F302R8 (Arm Cortex-M4), written from
scratch: no HAL, no CubeMX, no FreeRTOS.

It lets a microcontroller run several independent tasks on one CPU. Each task is written as
its own endless loop with its own stack, and the kernel switches between them on a timer.
The tasks don't have to cooperate or know about each other.

**Current state:** the kernel runs tasks by priority on real hardware, and a waiting task uses no
CPU time. Critical sections protect short pieces of code, but there are no locks, semaphores or
queues yet, so it isn't ready for use in a real project. You can already build it, run it and
follow how it works.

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

*Last updated 2026-12-29.*

| Works today | Not there yet |
|---|---|
| Fixed priorities: a more important task interrupts a less important one as soon as it wakes | Changing a task's priority while it runs |
| Blocking delays: a waiting task uses no CPU time | Locks, semaphores or queues |
| Critical sections that can be nested | |
| Tasks of equal priority take turns, for as long as you configure | Measured timing, such as what each switch costs |
| As many tasks as you configure, each with its own 512-byte stack | Different stack sizes for different tasks |
| An interrupted task resumes with its registers and local variables intact | Stack overflow detection |
| Common mistakes stop at a breakpoint instead of failing silently | Sleeping the CPU when there is nothing to do |

The switching, delays, priorities and launch order were tested on the board, with up to three
tasks. The methods and results are in the [Phase 2](docs/phase-2-notes.md),
[Phase 3](docs/phase-3-notes.md) and [Phase 4](docs/phase-4-notes.md) notes.

The kernel itself takes about 1.4 KB of flash (unoptimized build). It uses 540 bytes of RAM
for each task you allow, nearly all of it stack, plus another 540 bytes for its own idle task.

---

## What comes next

| Phase | What it adds | Target | Status |
|---|---|---|---|
| 0 | Toolchain, startup code, linker script, serial output | | ✅ done 2026-09-01 |
| 1 | 1 kHz tick, tick-based delay, GPIO driver | | ✅ done 2026-09-10 |
| 2 | The context switch between two tasks | | ✅ done 2026-12-25 |
| – | Raise the clock from 8 to 64 MHz | | ✅ done 2026-12-26 |
| 3 | Task control blocks and a round-robin scheduler | | ✅ done 2026-12-27 |
| 4 | Task states, blocking delays, priorities, voluntary yield | | ✅ done 2026-12-28 |
| 5 | Critical sections, semaphore, mutex with priority inheritance, message queues, stack overflow detection | 2 January 2027 | ← **next** |
| 6 | Timing measurements and a full demo application | 7 January 2027 | |
| 7 | Fault decoding, asserts, documentation and cleanup | 10 January 2027 | |

**Predicted finish: 10 January 2027.** Phases 2 to 4 took four days at the end of December
2026, and the rest builds on them. The measurements wait for 7 January, when an oscilloscope and
logic analyzer are available.

Phase 6 will publish the context switch time, the worst-case interrupt latency, the cost of
the tick, and the RAM used per task. **None of these have been measured yet.**

---

## Before the first release

Things to settle before this is offered for others to use. The list grows as the kernel does.

- [ ] Choose a license. Until then, there is no permission to reuse the code.
- [ ] Decide on version numbers, and tag the first release
- [ ] Move the stack size into `m_kernel_config.h`, or document why not
- [ ] Run the README example on the board (so far it has only been compiled)
- [ ] Publish the Phase 6 measurements

---

## Try the demo

You need a **NUCLEO-F302R8** board and a USB cable, plus `arm-none-eabi-gcc`, GNU Make and
OpenOCD on your PATH. The Makefile assumes Windows. Exact versions are in the
[development guide](docs/development.md).

```
make
make flash
```

Then open the board's virtual COM port at 115200 baud, 8N1. After a short boot message, three
tasks of equal priority run. One changes the green LED every second and sends `A` every two
seconds. The others send `B` and `C` about ten times a second. Expect `BCBCBC...`, with an `A`
after about every 20 pairs.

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

#define M_CORE_CLOCK_HZ    8000000U  // the speed your CPU really runs at
#define M_TICK_RATE_HZ     1000U     // ticks per second
#define M_MAX_TASKS        2U        // the most tasks you will create
#define M_TIME_SLICE_TICKS 10U       // how long a task runs before an equal one gets a turn
```

The kernel doesn't set up the clock. `M_CORE_CLOCK_HZ` has to match what your own startup
code configured, or every time will be wrong. 8 MHz is what this chip runs at after a reset.
The demo raises it to 64 MHz in `src/clock.c`.

`M_MAX_TASKS` reserves memory for that many tasks, whether or not you create them all.

### 3. Create your tasks and start

```c
#include "m_kernel.h"

static volatile uint32_t busy_count;
static volatile uint32_t seconds;

// Never waits. It gets the CPU whenever nothing more important needs it.
static void busy_task(void) {
    for (;;) {
        busy_count++;
    }
}

// Runs once per second, and interrupts busy_task to do it.
static void seconds_task(void) {
    for (;;) {
        m_task_delay(M_MS_TO_TICKS(1000));
        seconds++;
    }
}

int main(void) {
    // Set up clocks and peripherals here, before starting the kernel.
    m_task_create(1, busy_task);
    m_task_create(0, seconds_task);  // lower number = more important
    m_kernel_start();  // never returns
}
```

`busy_task` never gives up the CPU, yet `seconds` keeps rising. That is preemption.

### How the kernel chooses a task

- **The most important task that is ready always runs.** A lower number is more important, and
  0 is the highest.
- **When a task wakes, it interrupts a less important one straight away.** It doesn't interrupt
  one of equal priority.
- **Tasks of equal priority take turns.** A turn is `M_TIME_SLICE_TICKS` of running time. If a more
  important task interrupts, the turn pauses and carries on afterwards. A task that delays or
  yields gives up the rest of its turn.
- **When every task is waiting, the kernel runs its own idle task.** You don't create it, and
  it doesn't count towards `M_MAX_TASKS`.

### Rules to know

- **A task must never return.** Write it as an endless loop.
- **Create between 1 and `M_MAX_TASKS` tasks**, all before `m_kernel_start()`.
- **A task that never waits blocks everything less important than it.** Those tasks never run.
  Give long-running work the least important priority, and have the others wait with
  `m_task_delay()`.
- **Don't delay or yield inside a critical section**, or with interrupts disabled any other way.
  The switch couldn't happen, so the kernel stops at a breakpoint instead.
- **Don't give tasks pointers to `main`'s local variables.** Starting the kernel discards
  `main`'s stack. Use `static` or global variables.
- **Keep stack use small.** Each task has 512 bytes, 64 of which are needed to save its
  registers. Nothing detects an overflow yet, so avoid `printf` and large local arrays in
  tasks.
- **Shared data isn't protected for you.** A switch can happen in the middle of `x++`. Put
  short updates to shared data inside a
  [critical section](#m_enter_critical_section-and-m_exit_critical_section).
- **The kernel owns SysTick, SVC and PendSV.** Defining any of those handlers yourself gives
  a `multiple definition` link error.
- **Don't start the kernel with interrupts disabled.** It causes a HardFault.

### When something is wrong

Mistakes the kernel can detect stop at a breakpoint, so a debugger shows where it happened.
With no debugger attached, the chip ends up in its HardFault handler instead.

| What you see | Likely cause |
|---|---|
| Stops in `m_task_create` | A `NULL` function, the reserved priority `UINT32_MAX`, more than `M_MAX_TASKS` tasks, or the kernel is already running |
| Stops in `m_task_delay` or `m_task_yield` | Called before `m_kernel_start()`, from an interrupt handler, or with interrupts disabled, such as inside a critical section |
| Everything stops, including the tick | A critical section was entered but never left |
| Build warning: `ignoring return value of 'm_enter_critical_section'` | The returned value has to be kept and passed to `m_exit_critical_section` |
| A task never runs | A more important task never waits |
| Build error: `too few arguments to function 'm_task_create'` | Code written before priorities. The priority is now the first argument. |
| Stops in `m_kernel_start` | No tasks were created |
| Stops in `m_trap_function` | A task returned |
| Link error: `multiple definition` of a handler | Your code also defines one of the kernel's handlers |
| Build error: `must be divisible by M_TICK_RATE_HZ` | The clock speed isn't an exact multiple of the tick rate |
| Build error: `M_MAX_TASKS` or `M_TIME_SLICE_TICKS` undeclared | It's missing from your `m_kernel_config.h` |
| Link error: `region RAM overflowed` | `M_MAX_TASKS` is too high for the RAM you have left |

---

## API reference

Everything here comes from `m_kernel.h`. Public names start with `m_` or `M_`.

| Name | Purpose | Call from |
|---|---|---|
| [`m_task_create`](#m_task_create) | Register a task | `main`, before start |
| [`m_kernel_start`](#m_kernel_start) | Start running tasks | `main`, once |
| [`m_task_delay`](#m_task_delay) | Wait without using CPU time | Tasks |
| [`m_task_yield`](#m_task_yield) | Let another task run now | Tasks |
| [`m_enter_critical_section`, `m_exit_critical_section`](#m_enter_critical_section-and-m_exit_critical_section) | Protect a short piece of code | Anywhere |
| [`m_kernel_get_tick_count`](#m_kernel_get_tick_count) | Read the time in ticks | Anywhere |
| [`m_kernel_is_running`](#m_kernel_is_running) | Check whether the kernel has started | Anywhere |
| [`M_MS_TO_TICKS`, `M_TICKS_TO_MS`](#time-conversion) | Convert between milliseconds and ticks | Anywhere |

### `m_task_create`

```c
void m_task_create(uint32_t priority, void (*task_function)(void));
```

Registers a function as a task and prepares its stack. The task doesn't run until
`m_kernel_start()`.

**A lower `priority` number means a more important task**, and 0 is the highest. Several tasks
can share a number. `UINT32_MAX` is reserved for the kernel's idle task. A task's priority
can't be changed later.

Stops at a breakpoint if `task_function` is `NULL`, if `priority` is `UINT32_MAX`, if
`M_MAX_TASKS` tasks already exist, or if the kernel is already running.

### `m_kernel_start`

```c
void m_kernel_start(void);
```

Starts the tick and runs the most important task. If several share that priority, the one
created first runs first. It never returns: after this, only tasks and interrupt handlers run.

Stops at a breakpoint if no tasks have been created.

### `m_task_delay`

```c
void m_task_delay(uint32_t ticks);
```

Makes the calling task wait, and lets other tasks run in the meantime. Use `M_MS_TO_TICKS` to
give the time in milliseconds.

- The task waits **at least** `ticks` full ticks. It becomes ready on the tick after that, so
  `m_task_delay(1000)` takes 1001 ticks.
- `ticks` is the earliest the task can run again. If a task of equal or greater importance is
  using the CPU then, the wait is longer.
- A loop that does some work and then delays repeats slightly slower than the delay, because
  the work and the extra tick add up.
- `m_task_delay(0)` is the same as `m_task_yield()`.
- Don't pass `UINT32_MAX`. The task would never wake.

Stops at a breakpoint if called before `m_kernel_start()`, from an interrupt handler, or with
interrupts disabled.

### `m_task_yield`

```c
void m_task_yield(void);
```

Ends the calling task's turn, so other tasks of the **same** priority can run. If there are none
ready, the calling task carries on. Less important tasks don't run: use `m_task_delay` to let them in.

Stops at a breakpoint if called before `m_kernel_start()`, from an interrupt handler, or with
interrupts disabled.

### `m_enter_critical_section` and `m_exit_critical_section`

```c
uint32_t m_enter_critical_section(void);
void m_exit_critical_section(uint32_t prev_state);
```

Code between the two can't be interrupted by another task or by an interrupt handler. Keep the
value that enter returns, and pass it to exit:

```c
uint32_t state = m_enter_critical_section();
shared_count++;
m_exit_critical_section(state);
```

- **They can be nested.** Exit puts interrupts back as they were at the matching enter, so an
  inner exit doesn't turn them on too early. Use a separate variable for each enter.
- **Every way out must go through exit**, including an early `return`. Otherwise interrupts stay
  off and the kernel stops switching tasks.
- **Keep them short.** Nothing else runs in the meantime, and the tick is late.
- Don't delay or yield inside one.
- They also work before `m_kernel_start()`.

The kernel can't detect an exit without a matching enter, or one given the wrong value.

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
| `M_MAX_TASKS` | The most tasks you can create. Each reserves 540 bytes of RAM, and the idle task takes 540 more. | At least 1, and it must fit in RAM |
| `M_TIME_SLICE_TICKS` | How many ticks a task runs before another of equal priority gets a turn. Shorter is more responsive, longer spends less time switching. 10 is a reasonable start. | At least 1 |

The stack size (512 bytes) is fixed inside `m_port.c` for now.

### Planned additions

| Phase | Addition |
|---|---|
| 5 | Semaphore, mutex, message queues |

---

## Repository guide

| Path | Contents |
|---|---|
| `src/m_*` | The kernel |
| `src/main.c` | The demo application |
| `src/gpio.*`, `uart.*`, `clock.*` | Small drivers and helpers for the demo |
| `src/startup.s`, `linker.ld` | Startup code, vector table and memory layout |
| `cmsis/` | Register definition headers from Arm and ST |
| [docs/development.md](docs/development.md) | Board details, toolchain, debugging, STM32F3 pitfalls, reference manuals |
| [docs/phase-0-1-notes.md](docs/phase-0-1-notes.md) | How bring-up went, and the problems found |
| [docs/phase-2-notes.md](docs/phase-2-notes.md) | How the context switch works, why it is built that way, and how it was tested |
| [docs/phase-3-notes.md](docs/phase-3-notes.md) | How the round-robin scheduler was built and tested |
| [docs/phase-4-notes.md](docs/phase-4-notes.md) | How delays, the idle task and priorities were built and tested, and their known limits |
| [docs/measurements.md](docs/measurements.md) | What will be measured with a scope or logic analyzer, and the results |
| [CLAUDE.md](CLAUDE.md) | Working notes for the next phase |
