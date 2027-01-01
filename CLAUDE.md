# Preemptive RTOS Kernel — STM32F302R8

## What this project is

A preemptive real-time kernel written from scratch for the STM32F302R8, targeting a
Cortex-M4. No HAL, no CubeMX, no FreeRTOS. The point is to build the scheduler, the
context switcher, and the synchronization primitives by hand, then measure them.

**This is a learning project.** See "How to work with me" below — it changes what
kind of help is useful.

---

## Hardware

| | |
|---|---|
| Board | NUCLEO-F302R8 (MB1136) |
| MCU | STM32F302R8T6 — Cortex-M4F, 72 MHz max, 64 KB flash, **16 KB SRAM** |
| Debug probe | On-board ST-LINK/V2-1, SWD |
| User LED | LD2 on **PA5** |
| User button | B1 on PC13 |
| Virtual COM port | USART2 on **PA2 (TX) / PA3 (RX)**, via ST-LINK, default 115200 |

The 16 KB SRAM is the real constraint. Budget 512 B–1 KB per task stack — comfortable
for 6–8 tasks, but there is no room to be careless.

### F3-specific gotchas

- **GPIO ports are on AHB, not APB2.** It is `RCC->AHBENR |= RCC_AHBENR_GPIOAEN`.
  Nearly every STM32 tutorial online is written for F1/F4 and will say `APB2ENR`.
  This is the single most common wasted hour on this chip.
- The M4 has an FPU. Build **`-mfloat-abi=soft`** for Phases 0–7. Floating-point
  context save (lazy stacking, S16–S31, the FP bit in EXC_RETURN) is a second hard
  problem stacked on the first. Add it deliberately, later.
- The chip resets to HSI (8 MHz). `clock_init()` raises it to 64 MHz through the PLL
  (HSI/2 x 16), the ceiling without HSE.

---

## Environment

- **OS: Windows.** User home is `C:\Users\hitar`. I type commands in PowerShell, sometimes
  `cmd.exe`. Started from either one, GNU Make runs its recipes through `cmd`, so recipes
  must use `del /Q` and `rmdir /S /Q`, never `rm -rf`.
- **Claude: run `make` with the PowerShell tool, not the Bash tool.** The Bash tool is Git
  Bash, where `make clean` prints an ignored error, exits 0 and deletes nothing (confirmed
  2026-12-24). A "clean build" run from there is not one.
- **PowerShell traps:** `ren` is `Rename-Item`, which refuses case-only renames; `curl` is
  `Invoke-WebRequest`, so native curl needs `curl.exe`. Prefer commands that work in both
  shells, or say which one is assumed.
- **`arm-none-eabi-gcc` 15.2.Rel1 (GCC 15.2.1)**, much newer than the tutorials being
  followed. GCC 15 defaults to `-std=gnu23`; the Makefile pins `-std=gnu11` deliberately,
  so don't remove that without discussing it. GCC 14+ made implicit declarations,
  int-to-pointer conversion and incompatible pointer types hard errors: the errors are
  correct, the old code was wrong.
- **`arm-none-eabi-gdb` 16.3.90** (same toolchain), **GNU Make 4.4.1** (winget,
  `ezwinports.make`), **OpenOCD xPack 0.12.0+dev-02228**. All on PATH. The OpenOCD PATH
  entry contains its version number, so a future `xpm install` will silently break it.

### Build and flash

- `make`, `make flash`, `make clean`. Flags: `-O0 -g3 -Werror -Wmissing-prototypes`,
  `-mfloat-abi=soft`, nano + nosys specs with a hand-written `_write()`.
- **After changing Makefile flags, run `make clean`.** Objects don't depend on the
  Makefile, so an incremental build keeps linking the old ones.
- A new non-`static` function needs a prototype (`-Wmissing-prototypes`), handlers
  included. Handler prototypes go in `m_port.h`.
- New sources go in `SRCS` by hand. `OBJS` uses `$(notdir ...)`, which flattens paths, and
  the pattern rules only look in `src/`: adding `src/kernel/` needs Makefile changes.
- The `Makefile` was written by Claude at my explicit request, unlike every other file. The
  no-code rule still applies to everything else. Why it is shaped the way it is:
  "Makefile" in the Phase 0-1 notes.

---

## Status

**Phases 0 to 4 and the PLL task are done, verified on hardware** (Phase 4 on 2026-12-28).
Image: **6032 text / 100 data / 4104 bss**. Three tasks at priority 1 sleep with
`m_task_delay`: `blink` (LD2, sends `A` every 2 s), `count` (sends `B`) and `countC` (sends
`C`), both every 100 ms. Serial shows about 20 `BC` pairs per `A`.

**Phase 5, step 1 (critical sections) is done.** On 2026-12-29 the board passed nesting, entering
with interrupts already masked, the masked-interrupts trap and the demo.

**Steps 2 to 5 (reasons for blocking, `wake_task`, semaphore, mutex without inheritance) are written. Step 6
(priority inversion) ran on the board on 2027-01-01:** High waited 527 ms with Medium busy for 500 ms, and
27 ms without Medium. That run covers blocking on a mutex, the handover in unlock, and `wake_task`.

**Not tested on the board yet:** the three-task demo since step 1 (it's inside `#if 0` in `main.c`, and should
still print about 20 `BC` pairs per `A`), everything about the semaphore, and the mutex's timeouts and traps.
Skipped for now (user's decision, 2027-01-01), so look there first if something built on them misbehaves.
**Next: step 7.**

**Phase 5 scope, decided 2026-12-29:** take and lock have timeouts, an ISR can give a semaphore,
and a task can hold more than one mutex.
Critical sections save and restore `PRIMASK` (the caller keeps the value) instead of using a nesting
counter, so they are safe when interrupts are already masked. Leaving without entering can't be detected.

**Phases renumbered the same day.** Queues and the stack overflow check moved into Phase 5,
Phase 6 is measurements and the demo, and Phase 7 is fault handlers, `assert` and cleanup. There is
no Phase 8. The older notes in `docs/` and the todo in `gpio.c` use the old numbers: their Phase 8
is now 6, and their Phase 6 is now part of 5.

**Phase 5 steps:** 1 critical sections; 2 separate the reasons for blocking, with timeouts;
3 one shared "make READY" path, callable from an ISR; 4 semaphore; 5 mutex without inheritance;
6 cause the inversion; 7 inheritance; 8 message queues; 9 stack overflow check at each switch;
10 wrap up.

**Target dates (user's, set 2026-12-29):** Phase 5 done 2026-12-31, latest 2027-01-02. Documentation
of what exists, then measurements on 2027-01-07, then improvements. Everything done by 2027-01-09,
latest 2027-01-10. The old week estimates were far too long: don't plan from them.

**No oscilloscope or logic analyzer until 2027-01-07.** Everything that needs one goes in
[docs/measurements.md](docs/measurements.md), to be measured in one session. Tag the commit for each,
especially the mutex before inheritance.

### Records of finished work

Not loaded automatically. Read the matching section before working on:

| Topic | Where |
|---|---|
| CMSIS headers, wrong-chip traps | [Phase 0-1 notes](docs/phase-0-1-notes.md): Done |
| `startup.s`, vector table, handler names | Phase 0-1: Vector table facts; Phase 0 - COMPLETE |
| UART, GPIO registers, CMSIS naming, `printf`, linker script | Phase 0-1: Phase 0 traps |
| Clock tree, SysTick setup | Phase 0-1: Phase 1 step 1; SysTick facts |
| **PLL**, baud asserts, expected clock register values | Phase 0-1: PLL; PLL to 64 MHz |
| `MS_TO_TICKS` rounding and overflow, macro and assert bugs | Phase 0-1: ms <-> ticks; macro arithmetic |
| GPIO driver design | Phase 0-1: Phase 1 step 3 |
| `Makefile` and `openocd.cfg` reasoning | Phase 0-1: openocd.cfg; Makefile |
| How the switch works, faults to expect | [Phase 2 notes](docs/phase-2-notes.md): Phase 2, the plan |
| Why SVC launch, SysTick ownership, header layout | Phase 2: Phase 2 design review |
| How each switch step was verified, and the `R4-R11` test | Phase 2: Build record; design review |
| Full debugging and verification detail | Phase 2: Verification techniques; Debug-session facts |
| TCB layout, `select_next_task`, calling C from PendSV | [Phase 3 notes](docs/phase-3-notes.md) |
| States, idle, `m_task_delay`, priorities, turns between equal tasks, FreeRTOS comparison, how each was tested | [Phase 4 notes](docs/phase-4-notes.md) |

### Open, not blocking

- The serial output of the Phase 4 preemption test was never recorded, so nothing on file
  shows a less important task being starved by a busy one.
- Whether to offer an app tick hook (FreeRTOS `vApplicationTickHook`). Undecided.
- **Stale `todo:` comments**, six: `main.c` on `setvbuf`; `uart.c` on `_write`;
  `startup.s` on `bcs`; two in `gpio.c` (the `MODER` arithmetic, and
  bumping `OSPEEDR` for PA5); `m_port.c` on the three `ldr`s before `msr msp`. All but the
  `OSPEEDR` one are answered in the notes.

---

## Clock facts

- `clock_init()` in `clock.c` sets the registers. `clock.h` only *describes* them, and
  `BRR` and the SysTick reload are calculated from it. **Change both together:** no assert
  can tell when they disagree.
- HCLK is 64 MHz and PCLK1 is 32 MHz (APB1 max is 36). 1 ms = 64000 cycles.
- `SystemCoreClock` is *declared* by `system_stm32f3xx.h` but never *defined*, because
  `system_stm32f3xx.c` was deliberately not kept. Using it compiles and fails at link. The
  fix is `clock.h`, **not** adding ST's file back.

---

## Phase 5 starting point

**The scheduler today, all in `m_port.c`:**

- `m_tcb_t` holds `saved_sp`, `sleep_time` (the start tick), `num_of_ticks_asked`, `priority`,
  `ticks_left_in_turn`, `queue_position`, `addr_of_waiting` (the object it's blocked on, `NULL` for a
  delay), `wake_reason` (`TIMED_OUT` or `OBTAINED`) and `state` (`TASK_READY` or `TASK_BLOCKED`).
  32 bytes. Running is implied by `current_tcb`.
- **`wake_task(tcb, reason)` is the only way to make a blocked task READY.** It writes `wake_reason`,
  clears `addr_of_waiting`, sets `TASK_READY` last, and pends PendSV if the task is strictly more
  important than `current_tcb`. The caller must hold a critical section that also covers its check that
  the task is still BLOCKED. Otherwise a give and a timeout could both wake it.
- **`select_next_task` masks interrupts for its whole search**, so an ISR can't wake a task whose slot was
  already passed. Masked time grows with the task count. It is measured in Phase 6. If it is too long,
  the options are `BASEPRI`, then a READY list per priority.
- Asking for `UINT32_MAX` ticks means wait forever: SysTick's `>` can never be true.
- **A lower priority number is more important.** `IDLE_PRIORITY` is `UINT32_MAX`.
- `tcbs[M_MAX_TASKS + 1]` and `task_stacks[M_MAX_TASKS + 1]` are matched by row. The idle task
  has the last slot, `M_MAX_TASKS`, and isn't counted in `task_count`.
- `current_tcb` points at the running task's TCB. `current_tcb - tcbs` is the task number.
- `select_next_task()` answers *who next*: the lowest priority number among READY tasks, and on a
  tie the one that joined the back of the line longest ago. Idle if none is READY. It searches
  `tcbs[]` from slot 0, so where `current_tcb` points doesn't affect the result.
- **Turns.** `SysTick_Handler` counts down only the running task's `ticks_left_in_turn`. When it is
  0, `select_next_task` refills it and moves the task to the back of the line by copying
  `next_queue_position`. A preempted task still has ticks left, so it keeps its place and resumes.
- **`next_queue_position` changes only in `select_next_task`.** That runs in PendSV, where nothing
  can interrupt it halfway. `task_yield_work` just sets `ticks_left_in_turn` to 0. Moving
  the counter into it would be a race.
- **`task_yield_work` is `static` and unchecked, for kernel code.** `m_task_yield` is the public
  version: it checks the caller, then calls it.
- **To block a task:** enter, write the TCB, call `task_yield_work`, leave. PendSV stays pending while
  masked, and the switch happens at leave, which is why leave ends with an `ISB`. With the yield after
  leave, a tick in between made the task yield a second time when it woke.
- *Switch now* is answered by whoever pends PendSV: `m_task_yield` and `m_task_delay` (through
  `task_yield_work`), and `SysTick_Handler`, either because a **strictly** more important task woke or
  because the running task used up its turn.
- `m_kernel_start` points `current_tcb` at idle and calls `select_next_task()` to choose the
  first task.
- `M_TIME_SLICE_TICKS` (10) in `m_kernel_config.h` is the length of a turn. `STACK_SIZE` (512) is
  still private to `m_port.c`.

**What Phase 5 runs into:**

- **Anything that blocks a task must set its time fields too**, or SysTick wakes it using the times
  left from its last delay.
- **Pending PendSV with interrupts masked doesn't switch until they are unmasked.** A task that
  marks itself BLOCKED inside a critical section keeps running until it leaves it.
- **Priority inheritance changes `priority` while tasks run**, so the original value has to be
  kept somewhere.
- **A timeout and a give can hit the same waiter.** Exactly one may win, and the task has to learn
  which.
- **Holding several mutexes:** unlocking one can't just restore the original priority, because
  another held mutex may still have waiters. A waiter that times out also changes what the owner
  should have. Owners can themselves be blocked, so inheritance may have to pass along a chain.

**Constraints any scheduler change has to respect:**

- **Saved SP is the first TCB member**, offset 0, with
  `_Static_assert(offsetof(...) == 0)` in the same file. The handlers are `naked` with
  *basic* asm, which can't take `offsetof` operands.
- **Calling C from PendSV:** `bl` overwrites `LR`, which holds EXC_RETURN, so it is pushed
  with `r4` (AAPCS 8-byte alignment). The callee may also trash `R0-R3` and `R12`, so PendSV
  reloads `r1` and `r2` afterwards.
- **Variables read only from asm need `__attribute__((used))`.** At `-O2` GCC deletes them
  otherwise.
- **"Current" is updated in PendSV.** That is race-free *only while SysTick and PendSV
  share a priority*. The one exception is `m_kernel_start`, before any task has run.
- **PendSV must stay at the lowest priority.** If it preempted an ISR, the live `R4-R11`
  would be the ISR's, saved as the task's.
- Task functions are application code. The kernel gets a function pointer, and could pass
  an argument through the forged `R0`. The task number isn't exposed.
- Stacks are 512 B with no `printf` in tasks. A task that calls `printf` needs several
  hundred bytes more.

**The mechanism as built:**

- Saved context is 16 words / 64 bytes. From the saved SP upward:
  `R4-R11, R0, R1, R2, R3, R12, LR, PC, xPSR`. The hardware does the last eight, PendSV
  does `R4-R11`.
- Forged frame: `xPSR` = `0x01000000` (T bit), `PC` = task with **bit 0 clear**, `LR` =
  `m_trap_function`. Vector table entries are the opposite: bit 0 **set**.
- `m_kernel_start` resets MSP from the vector table and runs `svc 0` in one asm block.
  `SVC_Handler` restores the task at `current_tcb`, writes `LR = 0xFFFFFFFD`, and enables SysTick there, so no
  switch can arrive before the first task runs. `CONTROL` is never written by hand.
- `svc` with PRIMASK set escalates to HardFault.
- Hardware may add a padding word to keep the stacked frame 8-byte aligned. It records
  that in stacked `xPSR` bit 9 and undoes it on return.

**Already known about later phases:**

- `gpio_init_output` is read-modify-write, so it uses a critical section.
  `gpio_write_pin` uses `BSRR`/`BRR` and doesn't.
- **Phase 7:** `HardFault_Handler` must pick MSP or PSP from EXC_RETURN bit 2 first thing,
  before a prologue moves MSP.
- **Phase 6:** measure at `-O2` and say so. Use `DWT->CYCCNT`; APB1 timers run at
  PCLK1 x 2 whenever `PPRE1 != 1`.
- **Phase 6, turn length:** use the measured switch time to work out what a turn costs, as switch
  time / turn length, and publish it for the default of 10 ticks. That default is a judgement,
  not a measurement.

---

## Working rules the finished phases settled

- **A header declares, never defines.** State is `static` in the `.c`, with an accessor. A
  macro only one module needs stays in that `.c`. An assert lives with the thing it guards.
- **Misuse traps (`__BKPT(0)`), it does not return early.** A silent return turns a
  visible hang into a wrong-timing bug.
- **Public APIs take ticks.** `M_MS_TO_TICKS` is applied at the call site and rounds up;
  `M_TICKS_TO_MS` truncates.
- **Include direction:** `clock.h` (board facts) -> `m_kernel_config.h` -> kernel.
  `clock.h` never includes a kernel file, and the kernel never includes `clock.h` directly.
- **A green `make` proves nothing about code with no callers.** `nm` the ELF for the
  symbol and watch the text size move.
- **After configuring a peripheral, read its registers back in GDB.** `-Werror` cannot
  catch the right bit written to the wrong register.

### Debugging

- **Start of session:** `target extended-remote localhost:3333`, `compare-sections`, then
  **always** `monitor reset halt` before `continue`. `compare-sections` overwrites RAM from
  `0x20000000`; skip the reset and `printf` HardFaults with `BFAR = 0x40480611`.
- **Never `monitor reset init`.** OpenOCD sets up the 64 MHz PLL itself there, which hides
  broken clock code.
- **Everything matches except `.data`** means GDB isn't connected and is comparing the ELF
  with itself.
- **Decoding a real fault:** read the registers, frame and RAM **first**, then run
  `compare-sections` to decide whether to believe them. A decode against a mismatched
  image is fabricated evidence, and it looks convincing.
- **Read `print/x $lr` before the stacked frame, and never use bare `$sp`.** EXC_RETURN
  bit 2 set -> `x/8wx $psp`, clear -> `x/8wx $msp`. Bit 3 clear means the fault was inside
  a handler. The 7th word is the faulting PC, if the handler pushed nothing.
- `BFAR`/`MMFAR` mean something only if `BFARVALID`/`MMARVALID` is set in CFSR. CFSR and
  HFSR bits are sticky: a reset before the run avoids decoding an old fault.
- **6 breakpoints, 4 watchpoints.** A watchpoint on `current_tcb` halts on every
  switch at full speed. Check that GDB says **"Hardware"** watchpoint. DWT can't see writes
  made by the debugger.
- SysTick stops while the core is halted, so tick intervals across a halt undercount.
- **`bt` inside a task ends in a made-up caller**, often `__NVIC_SetPriority`. Nothing called
  the task, so ignore it.
- **To look at a running board without halting it:** OpenOCD's `read_memory` reads RAM over SWD
  while tasks run. Take the addresses from `nm`.
- **Test priorities with a task that never sleeps.** If every task sleeps, any priorities give
  the same output.
- `$control` reads SPSEL = 0 in any handler; check it from task code.
- File statics need the qualifier: `print 'm_port.c'::tick_count`.
- `call f()` that hits a `BKPT` leaves a dummy frame: `monitor reset halt`, start clean.
- **A `volatile` local counter does not prove `R4-R11` are saved** (at `-O0`, locals live on
  the stack via `R7`). Rerun the GDB register test from the Phase 2 design review whenever
  PendSV changes.
- **`objdump -d` the function and read the constant that reaches the register.** Works
  with no board.
- **To test compile-time logic that is degenerate at the real configuration:** include the
  real header, `#undef` and redefine the constant, `_Static_assert` the results. Use for
  TCB size and stack alignment in Phases 3 and 7.

---

## Project layout

```
preemptive_rtos_kernel/
├── cmsis/          (vendored headers only)
├── src/
│   ├── clock.c     (clock_init - PLL to 64 MHz; expected register values in a comment)
│   ├── clock.h     (SYSCLK/HPRE/PPRE1 inputs; HCLK_HZ + PCLK1_HZ derived; asserts)
│   ├── gpio.c/.h   (gpio_init_output, gpio_write_pin; pin is an index, not a mask)
│   ├── main.c      (.data/.bss acceptance checks, the three demo tasks, kernel start)
│   ├── m_kernel.h  (PUBLIC: M_MS_TO_TICKS, M_TICKS_TO_MS, m_task_create, m_kernel_start,
│   │                m_task_delay, m_task_yield, m_enter/m_exit_critical_section, m_kernel_get_tick_count, m_kernel_is_running)
│   ├── m_kernel_config.h (user-written: M_CORE_CLOCK_HZ = HCLK_HZ, M_TICK_RATE_HZ, M_MAX_TASKS, M_TIME_SLICE_TICKS)
│   ├── m_port.c    (stacks, TCBs, select_next_task, task create/delay/yield, idle, start, SVC/PendSV/SysTick handlers; all state
│   │                is static here)
│   ├── m_port.h    (internal: handler prototypes)
│   ├── startup.s
│   └── uart.c/.h   (uart2_init, uart2_putc, _write)
├── docs/
│   ├── development.md    (toolchain, debug session, F3 pitfalls, references)
│   ├── phase-0-1-notes.md
│   ├── phase-2-notes.md
│   ├── phase-3-notes.md
│   ├── phase-4-notes.md
│   └── measurements.md  (what to measure with a scope or logic analyzer, and results)
├── build/          (gitignored)
├── linker.ld, Makefile, openocd.cfg
└── CLAUDE.md, README.md
```

---

## Phase plan

| Phase | Content | Target | Status |
|---|---|---|---|
| **0-4** | Toolchain and startup; SysTick and GPIO; the context switch; TCBs and round-robin; states, blocking delay, yield, fixed priorities | | ✅ **done** (2026-12-28) |
| **5** | Critical sections (nestable), counting semaphore (timeouts, give from an ISR), mutex (timeouts, several held at once) with **priority inheritance** — implement the inversion bug first, measure it, then fix it. Fixed-size message queues (blocking send/receive with timeouts, usable from an ISR). Stack overflow detection (paint `0xDEADBEEF`, check watermarks at switch) | 2026-12-31, latest 2027-01-02 | ← **next** |
| **6** | **Prove it.** Everything in [docs/measurements.md](docs/measurements.md): GPIO toggle on task entry/exit captured on a logic analyzer; context switch latency in cycles via `DWT->CYCCNT`; worst-case interrupt latency published in the README; demo app: sensor task → queue → processing task → UART task with a mutex-protected resource | measure 2027-01-07 | |
| **7** | Fault handlers that decode CFSR/HFSR, `assert` in place of the repeated `BKPT` loops, stale todos, documentation, the README's release checklist | 2027-01-09, latest 2027-01-10 | |

**Scope discipline:** this is not a general-purpose RTOS. It is a *correct* one with a
small feature set and measured timing numbers. Four primitives plus a latency table
beats twenty half-tested APIs.

**Concepts to learn alongside:** critical sections and `PRIMASK` (`cpsid i`/`cpsie i`)
before `BASEPRI`, `DSB`/`ISB` placement, race conditions, priority inversion and
inheritance, deadlock, reentrancy.

### Reference documents

- **RM0365** — STM32F302 reference manual: RCC, GPIO, USART. Search it, don't read it.
  Table 41 is the vector table for this part, **not** Table 40.
- **PM0214** — SysTick, NVIC, SCB: the ARM peripherals RM0365 doesn't cover.
- **UM1724** — Nucleo-64 board user manual. Already read.
- **Joseph Yiu, _The Definitive Guide to ARM Cortex-M3 and Cortex-M4 Processors_**, with
  the **ARMv7-M Architecture Reference Manual (DDI 0403)** as the authority when Yiu is
  ambiguous.
- **Miro Samek, "Modern Embedded Systems Programming" (YouTube)** — lessons ~22–27
  build essentially this kernel in public.
- **FreeRTOS `portable/GCC/ARM_CM4F/port.c` and `portmacro.h`** — the Phase 2 switcher
  works, so reading these and diffing approaches is now fair game.

---

## How to work with me

The deliverable here is understanding, not a repository. A working kernel that I
didn't write teaches me nothing and is worthless in an interview.

**Write no code for me. This is a hard rule and it covers everything**, including what
an earlier version of this file exempted as "build plumbing":

- `linker.ld`
- `startup.s`
- `Makefile`, `openocd.cfg`, GDB configs, scripts
- The context switcher (PendSV handler, stack frame setup)
- The scheduler
- The synchronization primitives

The deliverable is understanding, not a repo. **Use the Socratic method.** Explain the
concept, tell me what the hardware requires and why, ask me what I think is happening,
review what I wrote, point at the bug. If I'm stuck, give me the next question to ask —
not the next line to type. I will type every line myself.

Explaining a directive's *semantics* (what `AT >FLASH` means, what `adapter speed`
controls) is the help I want. Emitting the finished file — even a "starting point" or
a snippet I'd only have to paste — is not, however boilerplate-ish it looks.

Still fine: throwaway test harnesses and verification scratch code that lives outside
the project tree and that I'm not meant to learn from, plus edits to this file and the notes in `docs/`.

Other standing preferences:

- **Never suggest STM32 HAL, CubeMX, or CubeIDE.** Using CMSIS headers for register
  definitions is not cheating; hand-writing peripheral offsets teaches nothing and
  introduces bugs. Writing my own startup, linker script, and scheduler *is* the
  project.
- Don't lower `-Werror`, `-O0`, or `-g3` to make something build. Fix the cause.
- When I paste a hard fault, walk me through decoding CFSR/HFSR and the stacked frame
  rather than guessing at the fix.
- Tell me when something I wrote is wrong, directly. Don't soften it.
- I'm on Windows, usually in PowerShell — check shell assumptions before handing me a command.

### Standing rule: the kernel is an API other people will use (from 2026-12-24)

Everything written from Phase 2 onward is designed as a library someone else drops
into *their* project. Learning to design a good API is part of the deliverable. Phase
0-1 code (`systick.c`, `gpio.c`, `uart.c`, ...) predates this and gets revisited later -
don't retrofit it now. Guide and review accordingly; for every new name, header and
handler ask "what happens to someone who includes this?"

- **Prefix: `m_` + module word, snake_case - `m_task_create`, `m_task_delay`, ...**
  snake_case because the project started that way (`systick_get_tick_count`,
  `gpio_init_output`); one style across kernel and drivers. The namespace is
  effectively `m_task_`/`m_queue_`/..., not the bare `m`. Every exported symbol and
  every kernel header carries it. C has one global namespace and include paths are
  flat - a user's `port.h` or `port_init()` would otherwise collide. (Hyphens are not
  legal in C identifiers. FreeRTOS's `x`/`v` are return-type markers, not a namespace -
  its namespace is the `Task`/`Queue` word.)
- **Everything not in the contract is `static`.** Same `.h`/`.c` split rule as before,
  now enforced for outsiders.
- **One public header** users include; port/internal headers are never included by
  application code.
- **Vector-slot ownership is an API decision.** A kernel that defines `SysTick_Handler`
  / `SVC_Handler` / `PendSV_Handler` claims those slots from the application. Decide it
  deliberately (see the design review in the Phase 2 notes). Decided: the kernel owns
  SysTick, SVC and PendSV.
- **The README is the user manual.** When a public name, setting, limit or trap changes,
  update its "Using the kernel", "API reference" and "Where it is now" sections in the
  same change. Document only what works today. Anything that must wait for the final release
  (licensing is one) goes on its "Before the first release" checklist.
- **Prefer API shapes whose misuse fails loudly** (link/compile error) over ones whose
  misuse fails silently. This is what decided SysTick ownership.
