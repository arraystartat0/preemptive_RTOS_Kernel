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
- Staying on default HSI (8 MHz) for now. PLL/clock-tree configuration is a separate
  rabbit hole and is not needed until much later.

---

## Environment

- **OS: Windows.** User home is `C:\Users\hitar`. I type commands in PowerShell, sometimes
  `cmd.exe` (see the shell note below). Started from either one, GNU Make runs its recipes
  through `cmd`, so recipes must use `del /Q` and `rmdir /S /Q`, never `rm -rf`.
- **Claude: run `make` with the PowerShell tool, not the Bash tool.** The Bash tool is Git
  Bash, where `make clean` prints an ignored error, exits 0 and deletes nothing (confirmed
  2026-12-24). A "clean build" run from there is not one.
- **Compiler: `arm-none-eabi-gcc` 15.2.Rel1 (Build arm-15.86), GCC 15.2.1, Dec 2025.**
  This is much newer than the tutorials and videos being followed. Consequences:
  - GCC 15 defaults to `-std=gnu23`. The Makefile pins `-std=gnu11` deliberately.
    Do not remove that pin without discussing it.
  - GCC 14+ made implicit function declarations, int-to-pointer conversion, and
    incompatible pointer types **hard errors**. Old copy-pasted startup code will
    fail to build. The errors are correct; the old code was always wrong.
  - Modern binutils warns about RWX segments on bare-metal linker scripts. Harmless
    on a Cortex-M with no MMU. Silenced with `-Wl,--no-warn-rwx-segments`.
- **OpenOCD: xPack 0.12.0+dev-02228-ge5888bda3 (2025-10-04).** Installed via
  `xpm install --global @xpack-dev-tools/openocd@latest`, binary at
  `C:\Users\hitar\AppData\Roaming\xPacks\@xpack-dev-tools\openocd\0.12.0-7.1\.content\bin`,
  added to user PATH. Note the version number is in that path — a future `xpm install`
  will silently break PATH.
- **`arm-none-eabi-gdb` 16.3.90.20250906-git** (Arm GNU Toolchain 15.2.Rel1), installed
  and on PATH alongside gcc at
  `C:\Program Files (x86)\Arm\GNU Toolchain mingw-w64-i686-arm-none-eabi\bin`.
- **GNU Make 4.4.1**, installed via `winget install ezwinports.make`, on PATH at
  `C:\Users\hitar\AppData\Local\Microsoft\WinGet\Packages\ezwinports.make_*\bin`.
  MSYS2 is still the better long-term option if a Unix-shaped shell becomes worth the detour.
- **Shell note:** commands often get run in PowerShell, not `cmd.exe`. The two differ in
  ways that bite — PowerShell's `ren` is an alias for `Rename-Item`, which **refuses
  case-only renames**; `curl` is an alias for `Invoke-WebRequest`, so native curl needs
  `curl.exe`. Prefer commands that work in both, or state which shell is assumed.

---

## Status

**Phases 0 and 1 are done**, verified on hardware (Phase 1 on 2026-09-10). Last image:
**6200 text / 96 data / 1368 bss**. LD2 blinks at 250 ms through the GPIO driver off a
1 kHz SysTick, while a counter prints over USART2.

The full record is in [docs/phase-0-1-notes.md](docs/phase-0-1-notes.md). It is not loaded
automatically. Read the matching section before working on:

| Topic | Section in the notes |
|---|---|
| CMSIS headers, wrong-chip traps | Done |
| `startup.s`, vector table, handler names | Vector table facts; Phase 0 - COMPLETE |
| UART, GPIO registers, CMSIS naming, `printf`, linker script | Phase 0 traps |
| Clock tree, SysTick setup | Phase 1 step 1 |
| `delay_ticks`, the `compare-sections` RAM fault, `static` in headers | Phase 1 step 2, and its traps |
| **PLL** (the task between Phase 2 and Phase 3) | PLL |
| `MS_TO_TICKS` rounding and overflow, macro and assert bugs | ms <-> ticks; macro arithmetic |
| GPIO driver design | Phase 1 step 3 |

What those phases settled that still applies:

- **`compare-sections` clean before believing any fault decode** - but capture the fault
  state first and `monitor reset halt` after, because it overwrites RAM (see
  "Verification techniques"). A decode against a mismatched
  image is fabricated evidence, and it looks convincing.
- **A green `make` proves nothing about code with no callers.** `nm` the ELF for the
  symbol and watch the text size move.
- **After configuring a peripheral, read its registers back in GDB.** `-Werror` cannot
  catch the right bit written to the wrong register.
- **A header declares, never defines.** State is `static` in the `.c`, with an accessor.
- **Misuse traps (`__BKPT(0)`), it does not return early.** A silent return turns a
  visible hang into a wrong-timing bug.
- **Public APIs take ticks.** `MS_TO_TICKS` is applied at the call site and rounds up;
  `TICKS_TO_MS` truncates.
- **Debug hardware: 6 breakpoints, 4 watchpoints.**

### In progress

**Phase 2 is COMPLETE, verified on hardware (2026-12-25).** Next: the PLL task (do the
`uart.c` baud rounding and asserts first, see "Open, not blocking"), then Phase 3.

**Phase 2 - the context switch.** See "Phase 2, the plan" below for the brief, and
"Phase 2 design review" right after it for the decisions made and the 10-step build
order. **Step 0 done, verified on hardware (2026-12-24)**: the kernel owns SysTick
through `m_kernel.h` / `m_port.c`, `systick.c`/`.h` are deleted, serial output is
unchanged, and `delay_ticks` before `m_kernel_start` traps at its `__BKPT`. Image:
6236 text / 96 data / 1376 bss.

**Steps 1-4 done, verified on hardware (2026-12-25).** Priority bytes read PendSV `0xf0`,
SysTick `0xf0`, SVC `0x00`. `m_task_create(fn)` in `m_port.c` forges a frame per task, and
both frames dumped correct word for word: markers in order, `LR` = `m_trap_function` (odd),
`PC` = the task (even), `xPSR` = `0x01000000`, saved pointers 512 B apart. `main.c`
registers `blink` (LD2, sends `A`) and `count` (`volatile` local counter, sends `B`);
6624 / 96 / 2416.

**Step 5 done, verified on hardware (2026-12-25): `blink` runs as a real task, launched
by `svc 0` from `m_kernel_start`.** At `break *blink`: `r4-r11` hold their markers, `sp` =
`psp` = `0x20000268` (top of row 0), `lr` = `m_trap_function`, `control` = `0x2`. LD2
blinks and `A` prints; `count` never runs yet. Image: **4888 / 96 / 2416** (smaller because
no `printf` with a `%` is left).

**Step 7 done, verified on hardware (2026-12-25): PendSV switches both ways**, pended by
hand with `monitor mww 0xE000ED04 0x10000000`. Leaving: the PC noted at Ctrl+C was exactly
the PC saved in `blink`'s frame. Returning: `blink` came back on its own stack with the
tick value it had read *before* the switch still in `r0`. The stop was right after a
`push {r7}`, so SP was only 4-aligned: the hardware added a padding word and set stacked
`xPSR` bit 9 (`0x81000200`), and removed it on the way back. **Not proven yet:** `r4-r6`
and `r8-r11`, because both tasks hold identical markers - that is step 9. `current_task_index`
and `task_stack_pointers` are `__attribute__((used))`: they are read only from asm, and at
`-O2` GCC deletes the array otherwise.

**Step 8 done, verified on hardware (2026-12-25): SysTick drives the switch.**
`SysTick_Handler` counts down `SWITCH_PERIOD_TICKS` (500) and pends PendSV at 0. Serial
showed 19-20 `B`s per two `A`s, steady over 20 `A`s (~40 s). Image: **4996 / 100 / 2416**.

**Step 9 done, verified on hardware (2026-12-25): tasks resume exactly.** From GDB, `count`
was given `0xB4B4B4B4`-style values in `r4-r6` and `r8-r11` while `blink` kept its original
markers; the task code was checked to use none of those registers. Both tasks still held
their own values at the first check and again after free-running, and `CFSR`/`HFSR` read 0.
The `count` local read 10 on its own stack at the first check.

**Two startup items, in the image that ran step 8 (2026-12-25):** SysTick is enabled in
`SVC_Handler` (step 6), and MSP is reset from the vector table right before the `svc`.
Expect `msp` = `0x20003fe0` at `break *blink`, not `0x20004000`: the `svc` pushes its own
32-byte frame on MSP and nothing ever pops it, since the return is to PSP. It was
`0x20003fd0`, so the reset reclaims 16 bytes here; more if `main` ever uses more stack.

**Clean build fixed (2026-12-24).** `-Wmissing-prototypes` was rejecting `_write` and
`SysTick_Handler`; both now have prototypes in their own `.c`. Clean build verified at
6200 / 96 / 1368. `SVC_Handler` and `PendSV_Handler` will need prototypes too. After
changing Makefile flags, run `make clean`: objects don't depend on the Makefile, so an
incremental build keeps linking the old ones.

Header layout decided (2026-12-24): `m_kernel.h` public, `m_port.h` internal,
`m_kernel_config.h` user-written. Tasks are handed over
with one `m_task_create` call each, then `m_kernel_start(void)`; the kernel uses the row
number as the task ID and doesn't expose it. Still undecided: whether to offer an app tick
hook.

### Open, not blocking

- **`uart.c` baud.** ~~`115200` is a bare literal~~ - now `BAUD_RATE` in `uart.c`.
  Still open: the division **truncates** instead of rounding (`(num + den/2) / den`),
  and the three asserts beside it are not written - `BRR` fits 16 bits, `BRR >= 16`
  (required at `OVER8 = 0`; confirm the wording in RM0365's USART chapter), and
  **achieved baud within ~2% of requested**. That last one turns "enabling the PLL
  broke the UART" into a build error naming the file. State the bound without
  subtracting unsigned values - compare scaled products; `115200 * 102` is nowhere near
  32-bit overflow. At 8 MHz the value stays 69 either way, which is exactly why to do
  it *before* the PLL lands and the fraction crosses .5.
- **Stale `todo:` comments**, now six: `main.c` on `setvbuf`; `uart.c` on `_write` and
  on the `BRR` derivation; `startup.s` on `bcs`; two in `gpio.c` (the `MODER`
  arithmetic, and bumping `OSPEEDR` for PA5). All but the `OSPEEDR` one are answered in
  the Phase 0-1 notes. Delete them or don't - they are not blocking anything.

Carried forward, still true:

- `SystemCoreClock` is *declared* by `system_stm32f3xx.h` but never *defined* -
  `system_stm32f3xx.c` was deliberately not kept. Using it compiles clean and fails at
  link. The fix is `clock.h`, **not** adding ST's file back. The same
  goes for the SysTick reload value: derive it from the clock inputs, never from
  `SystemCoreClock`.

### Not started

Phases 3-8. The PLL task is still slotted **between Phase 2 and Phase 3** (the PLL
section of the Phase 0-1 notes says why not before).

### Verification techniques worth reusing

- **`objdump -d` the linked function and read the constant that actually reaches the
  register.** Caught the `0xFFFFFFFF` and confirmed `movw r2, #7999`. Works with no
  board attached. Same family as the Phase 0 `.data` LMA check.
- **To test compile-time logic whose real configuration makes it degenerate:** include
  the real header, `#undef` the constant, redefine it, then `_Static_assert` the
  results. Macro bodies expand at *use* time, so this re-points the shipped macro at a
  new configuration rather than testing a copy. At 1 kHz `MS_TO_TICKS` is the identity
  function and untestable in-project; at 100 Hz and 300 Hz it is not. **Test truncation
  cases *and* exact-multiple cases** - they catch opposite bugs (`+0` vs `+D`). Reuse
  for TCB size and stack alignment in Phases 3 and 7.
- **`compare-sections` overwrites RAM: always `monitor reset halt` after it, before
  `continue`.** OpenOCD runs its checksum routine from `0x20000000` and does not restore
  what was there (`-work-area-backup 0`), so `.data` is garbage until startup recopies it.
  Skip the reset and `printf` HardFaults with `BFAR = 0x40480611` - that value means this,
  not your code. To decode a real fault, read the registers, frame and RAM **first**, then
  run `compare-sections` to decide whether to believe them.
- **`compare-sections` without `target extended-remote` compares the ELF with itself.** It
  still prints "matched" for everything except `.data`, which says `MIS-MATCHED!`. That
  exact pattern means the board isn't connected, and the "matched" lines prove nothing.
- **`compare-sections` in GDB** verifies flash matches the ELF. Run it before trusting
  any register readback - "source file is more recent than executable" is a real
  warning.

### SysTick facts (ARM's peripheral, not ST's)

- SysTick lives in the **System Control Space at `0xE000E010`** - it is ARM's, defined
  by the ARMv7-M ARM and documented in **PM0214**, not RM0365 (which only mentions
  that the external reference clock is HCLK/8). Definitions come from `core_cm4.h`,
  **not** the device header. There is no RCC enable bit for it.
- It runs *nothing*. Peripherals are clocked by the RCC tree; SysTick is a consumer of
  HCLK sitting alongside the CPU.
- Registers: `CTRL` (bit 0 ENABLE, 1 TICKINT, 2 CLKSOURCE, 16 COUNTFLAG), `LOAD`,
  `VAL`, `CALIB`.
- **Period is `LOAD + 1` cycles** - the counter includes 0. Hence `HCLK/rate - 1`.
- **`CLKSOURCE` and the reload value are one decision in two places.** Cleared means
  HCLK/8, and the reload would be 8x wrong with no error anywhere.
- Writing `VAL` clears the counter to 0 *and* clears COUNTFLAG - it does not load what
  you wrote. Writing `LOAD` while running takes effect at the next wrap. Order must be
  `LOAD` -> `VAL` -> `CTRL`.
- **COUNTFLAG is read-clear, and a GDB read clears it.** Do not poll it if you use the
  interrupt. Seeing `0x10007` then `0x7` on two reads is the flag doing its job.
- `SysTick_IRQn` is **-1**, so `NVIC_SetPriority` dispatches to `SCB->SHP`, not
  `NVIC->IP`. The byte is at `0xE000ED23`; with `__NVIC_PRIO_BITS` = 4 the value is
  shifted into the high nibble, so priority 15 reads as **`0xf0`**.
- Lowest priority is deliberate - a tick handler must never delay a device interrupt.
  Same reasoning puts PendSV at the bottom in Phase 2.

### Debug-session facts learned the hard way

- **SysTick stops counting while the core is halted in debug.** `VAL` frozen at a
  breakpoint is *expected*, not a fault. Any tick-based interval measured across a
  halt undercounts. This makes "stopwatch + breakpoint" self-contradictory for rate
  measurement, and makes breakpoint-to-breakpoint deltas the *right* way to measure
  execution time.
- **The `200000` spin loop actually takes 274 ms, not the predicted 250** - about 11
  cycles/iteration rather than 10. The remainder is the unbuffered `printf`, roughly
  87 us per character at 115200.
- **Stopwatch-vs-tick cannot resolve better than ~1%.** Reaction time is +/-0.83% over
  60 s and HSI is +/-1%. The 60620/60 s reading is *consistent with* 1 kHz and proves
  nothing finer. A real number needs a better reference - an argument for HSE.
- In gdb, a `static` file-scope variable needs the file qualifier:
  `print 'm_port.c'::tick_count`. `tick_count` is at `0x20000064`.
- **`(gdb)` and `>` in notes are prompts, not part of the command.** For a one-shot
  from PowerShell: `arm-none-eabi-gdb -batch -ex "x/a 0x0800003c" build/firmware.elf`.
- **A watchpoint halts the target by itself** - no Ctrl+C. `watch *(uint32_t *)ADDR`,
  then `continue`; it stops on the write and prints old/new values. Check the word
  **"Hardware"** in GDB's confirmation: this chip has 4 DWT comparators, so it runs at
  full speed. A plain "Watchpoint" means GDB fell back to software single-stepping.
  A watchpoint that *never trips* while the symptom still occurs means the **CPU** didn't
  do the write. It does not mean the memory is fine: DWT can't see writes made by the
  debugger, which is how `compare-sections` corrupted `_impure_ptr` unnoticed in Phase 1.
- **`BFAR` / `MMFAR` are only meaningful when `BFARVALID` / `MMARVALID` is set** in
  CFSR. Read otherwise, they hold stale garbage (`0xe000edf8` was observed on a run
  with `CFSR == 0`). Check the valid bit before believing the address.
- **CFSR and HFSR bits are sticky** (write-1-to-clear) and accumulate across faults.
  `monitor reset halt` before reading, or you may be decoding a previous run's fault.
- **`call f()` from GDB that hits a `BKPT`** leaves a dummy frame on the target stack
  ("GDB remains in the frame where the signal was received"). Do not unwind it by
  hand - `monitor reset halt` and start clean.
- **Faulting-PC lookup without a board:** `arm-none-eabi-objdump -d --start-address=
  <pc-0x20> --stop-address=<pc+0x20> build/firmware.elf`, or `nm -n` and find the last
  symbol below the PC. The hardware-stacked frame is `R0, R1, R2, R3, R12, LR, PC,
  xPSR`, so `x/8wx <frame>` in a handler that pushes nothing puts the **7th word** at the
  faulting instruction - **but `<frame>` is not `$sp`.** The core stacks the frame on
  whichever stack was active when the fault hit, and `$sp` inside any handler is MSP.
  Through Phase 1 those were the same stack (`SPSEL` = 0), so `x/8wx $sp` worked by
  accident of configuration. Once tasks run on PSP, a task fault stacks on PSP and
  `x/8wx $sp` decodes stale MSP contents - plausible, self-consistent, fictional.
  **Read `print/x $lr` first.** EXC_RETURN bit 2 names the stack: clear -> `$msp`,
  set -> `$psp` (`0xFFFFFFF1` handler/MSP, `0xFFFFFFF9` thread/MSP, `0xFFFFFFFD`
  thread/PSP). Bit 3 clear means the fault was *inside a handler* - a fault in PendSV
  itself lands on MSP even though the tasks live on PSP. Then `x/8wx $psp` or
  `x/8wx $msp`, never bare `$sp`. Phase 7's real `HardFault_Handler` has to make the
  same decision in code, first thing, before its prologue moves MSP.

---

## Project layout (actual, as of Phase 2 complete)

```
preemptive_rtos_kernel/
├── cmsis/
│   ├── Include/                     (core_cm4.h, cmsis_gcc.h, ...)
│   └── Device/ST/STM32F3xx/Include/ (stm32f302x8.h, stm32f3xx.h)
├── src/
│   ├── clock.h     (SYSCLK/HPRE/PPRE1 inputs; HCLK_HZ + PCLK1_HZ derived; asserts)
│   ├── delay.c     (delay_ticks - spins on the kernel tick; __BKPT before start or in an ISR)
│   ├── delay.h     (delay_ticks decl only)
│   ├── gpio.c      (gpio_init_output, gpio_write_pin via BSRR/BRR; static port->AHBENR
│   │                lookup; __BKPT on bad port or pin)
│   ├── gpio.h      (GPIO_state enum, the two decls; pin is an index, not a mask)
│   ├── main.c      (.data/.bss acceptance checks, the blink and count tasks, kernel start)
│   ├── m_kernel.h  (PUBLIC: M_MS_TO_TICKS, M_TICKS_TO_MS, m_task_create, m_kernel_start,
│   │                m_kernel_get_tick_count, m_kernel_is_running)
│   ├── m_kernel_config.h (user-written: M_CORE_CLOCK_HZ = HCLK_HZ, M_TICK_RATE_HZ)
│   ├── m_port.c    (stacks, m_task_create, start, SVC/PendSV/SysTick handlers; all state is
│   │                static here)
│   ├── m_port.h    (internal: handler prototypes)
│   ├── startup.s
│   ├── uart.c      (uart2_init, uart2_putc, _write)
│   └── uart.h
├── docs/
│   └── phase-0-1-notes.md  (record of the finished phases)
├── build/          (gitignored)
├── linker.ld
├── Makefile
├── openocd.cfg
├── CLAUDE.md
├── README.md
└── .gitignore      (build/ *.o *.elf *.bin *.map)
```

`constants.h` was deleted; `clock.h` replaces it. Still a flat `src/`, so the
`$(notdir ...)` caveat in the Makefile section has not bitten yet - it will if
Phase 3 adds `src/kernel/`.

**The .h/.c split rule being applied here:** C has no access control. `#include` is
literal text substitution, and a macro defined in a `.c` has no linkage and never
reaches the object file. So "private" is enforced *only* by which file you type it in.
Test: does anything outside this module need it? The ms/tick conversions are public
contract -> `m_kernel.h`. `SYSTICK_RELOAD_VALUE` is the arithmetic that happens to satisfy
that contract, and only `m_port.c` programs `LOAD` -> `.c`. **An assert lives with the
thing it guards**, which is why the clock-tree exactness asserts sit in `clock.h` and the
reload asserts sit in `m_port.c`.

Include direction: `clock.h` (board facts) -> `m_kernel_config.h` -> kernel. `clock.h`
never includes a kernel file, because `uart.c` needs it with or without the kernel.

### openocd.cfg

```tcl
source [find interface/stlink.cfg]
transport select swd
source [find target/stm32f3x.cfg]
adapter speed 1000
```

The ST-LINK only offers fixed divisors, so 1000 gets clamped and every connection
prints `Unable to match requested speed 1000 kHz, using 950 kHz` twice. Purely
cosmetic — it clocks at 950 either way. Setting it to 950 silences the noise.

**This file is only loaded automatically when OpenOCD is invoked with neither `-f`
nor `-c`.** The Makefile's `flash` recipe passes `-c`, so it must also pass
`-f openocd.cfg` explicitly.

### Makefile

The real file is at `Makefile` in the repo root — no copy is kept here, so it can't go
stale. **Written by Claude at my explicit request**, unlike every other file in this
project; the standing no-code rule below still applies to everything else.

Five things it does beyond the original hand-sketched draft, each for a reason:

1. **`ARCH` as a shared variable** spliced into *both* `CFLAGS` and `LDFLAGS`. The
   draft had the arch flags on compile only. That works under `-nostdlib` because no
   libraries get linked — but the moment `printf` pulls in a multilib, the driver uses
   `-mcpu`/`-mthumb`/`-mfloat-abi` to choose which build of libc to link. Without them
   on the link line you get float-ABI errors that read like nonsense.
2. **`-MMD -MP` plus `-include $(DEPS)`.** The draft had no header dependency tracking
   at all — editing a header rebuilt nothing and you'd link a stale object. GCC writes
   a `.d` per object listing every header it consumed; make reads them back as extra
   rules. `-MP` adds phony targets so deleting a header doesn't break the build. (`.s`
   files produce no `.d` — lowercase `.s` skips the preprocessor — and the leading `-`
   on `-include` handles the absence silently.)
3. **`| $(BUILD)` order-only prerequisite.** Two problems in one: cmd's `mkdir` errors
   if the directory exists, and writing objects into `build/` bumps its mtime so
   everything would rebuild forever. Order-only means "ensure it exists, ignore its
   timestamp," so `mkdir` runs exactly once.
4. **Leading `-` on the `clean` recipe** so a second `make clean` doesn't abort. See
   the Bash-tool note under "Environment" for what this also hides.
5. **`-f openocd.cfg` in the `flash` recipe** — mandatory, see "openocd.cfg" above.

`-O0 -g3` is deliberate: at higher optimization levels GDB lies about variables, and
this project lives in GDB. Note for Phase 8 — a context-switch latency measured at
`-O0` is not a number worth publishing; measure at `-O2` and say which. `-Werror` from
day one is deliberate too: an ignored warning in a context switcher is a hard fault
three weeks later.

`-nostdlib` held until Phase 0 step 8 and is now
`--specs=nano.specs --specs=nosys.specs` plus a hand-written `_write()`.

Known simplification: `OBJS` uses `$(notdir ...)`, which flattens paths. Fine for a
flat `src/`; it breaks the day `src/kernel/sched.c` and `src/sched.c` both exist.
Phase 3 is when that becomes likely.

---

## Phase 2

### Phase 2, the plan

**Goal, stated precisely:** two tasks, each an infinite loop with its own stack, each
doing something *visibly distinct* (different LED pattern, or a private counter
inspectable in GDB). SysTick decides to switch every N ticks; PendSV performs the
switch. No TCB struct, no scheduler, no priorities, no blocking - a hardcoded pair and
a "which one is running" pointer. **Pass criterion: a task interrupted mid-loop resumes
with every register and its local variables exactly as it left them**, and the other
task's state is untouched. Everything after Phase 2 is bookkeeping around this
mechanism.

**The mechanism has two halves, and the boundary between them is the whole trick.**

1. *Hardware half.* On exception entry the core pushes 8 words - `xPSR, PC, LR, R12,
   R3, R2, R1, R0` (that order, top of stack downward) - onto the stack that was active
   in thread mode, then loads a magic value into `LR` (**EXC_RETURN**). On `bx lr` with
   that magic value, it pops the same 8 words from whichever stack the EXC_RETURN bits
   name and resumes at the popped `PC`. Everything the AAPCS calls caller-saved is
   handled here for free.
2. *Software half.* `R4-R11` are callee-saved: the hardware does **not** stack them,
   because a normal handler is a function and functions preserve those. A context
   switch is the one "function" that returns to a *different* caller, so the handler
   itself must push `R4-R11` onto the outgoing task's stack, swap the stack pointer,
   and pop `R4-R11` from the incoming task's stack, *then* `bx lr`. 8 + 8 = **16 words =
   64 bytes per task frame** with the FPU off (`-mfloat-abi=soft`; this is why).

**Six things the hardware requires, each a Phase 2 sub-step:**

- **Two stack pointers.** Handlers run on `MSP`; tasks run on `PSP`. Selected by
  `CONTROL.SPSEL` (bit 1), and by the EXC_RETURN value on exception return:
  `0xFFFFFFF9` = return to thread mode on MSP, `0xFFFFFFFD` = return to thread mode on
  PSP. The switcher reads/writes `PSP` explicitly (`MRS`/`MSR` with the special
  register name) - `SP` inside the handler *is* `MSP`, so pushing to "the stack" there
  saves onto the wrong one. This is the first bug everyone writes.
- **Why PendSV, not SysTick directly.** SysTick can fire while a device ISR is running.
  If SysTick did the switch, it would "return" into a task while that ISR is still
  half-finished on the MSP. PendSV at the *lowest* priority (same 15 as SysTick) is
  guaranteed to run only when no other handler is active, and tail-chains straight
  after SysTick with no extra thread-mode round trip. SysTick's job is to *decide* and
  set `SCB->ICSR` `PENDSVSET`; PendSV's job is to *do*. Set both priorities
  explicitly; the SysTick one is already 15 from Phase 1.
- **A fabricated first frame.** A task that has never run must look, to the restore
  path, exactly like a task that was interrupted at its entry point. So its stack is
  pre-painted with a 16-word frame: `xPSR` with **bit 24 (T) set** - `0x01000000` -
  or the first return takes `INVSTATE`; `PC` = the task function; `LR` = somewhere
  safe to land if the task ever returns (a trap, not garbage); `R0-R3, R12, R4-R11` =
  anything, and recognisable patterns (`0x04040404` in R4, etc.) make a wrong-order
  frame obvious in `x/16wx`. The saved `PSP` for that task points at the *bottom* of
  this frame (lowest address), because the restore pops upward.
- **Alignment.** The stacks are `static` arrays in `.bss`, 8-byte aligned
  (`aligned(8)`), size a multiple of 8. The frame is 64 bytes so alignment survives a
  switch, but a task that calls `printf` needs several hundred bytes of headroom -
  budget 512 B each for Phase 2, or keep `printf` out of the tasks and observe via
  GDB. Reuse the `.if`/`.error` trick from `startup.s` (or `_Static_assert` in C) for
  the size and alignment.
- **The handler must be `naked`.** A normal C function gets a compiler prologue that
  pushes registers and may move `SP`. In the switcher that prologue lands on the MSP
  between exception entry and your code, corrupting the frame arithmetic. `naked`
  means the body is *only* what you write, in inline assembly, and must end with its
  own `bx lr`. Block moves (`STMDB`/`LDMIA` with writeback) save/restore `R4-R11` in
  one instruction each; look up what the `!` writeback does before using it.
- **Bootstrapping the first task.** `main` runs on the MSP. The first task must start
  on the PSP with `CONTROL.SPSEL` set, and there is no "previous task" to save. Two
  honest options: (a) set `PSP` to task 1's pre-painted frame, set `CONTROL`, `ISB`,
  and make the switcher's save path skip when "current" is null; or (b) trigger the
  very first switch via `SVC` so the hardware performs a real exception return into
  the fake frame. **Decided: (b)** - reasons in the design review below. Phase 3's kernel
  start call is this decision made permanent. Under (b) `CONTROL` is never written by
  hand; if that ever changes, `ISB` after the write is mandatory (ARMv7-M ARM B1.4.4).

**Verification plan (decide it before writing the handler):**

- Watchpoint on the current-task pointer - the single most useful tool in the project.
  It halts on every switch at full speed; `bt` and `x/16wx $psp` from there.
- Break inside PendSV: `print/x $lr` must be `0xfffffffd`. `x/8wx $psp` should decode as
  the hardware frame with an **even** `PC` and bit 24 set in `xPSR`. Check SPSEL in
  `$control` from *task* code, not here: exception entry clears it, so it reads 0 in any
  handler.
- Each task keeps a `volatile` local counter. After a few hundred switches, both advance
  monotonically and neither has skipped or repeated. That proves separate stacks and the
  PSP swap, **not** `R4-R11` - "resumed exactly" also needs the GDB register test in the
  design review below.
- Measure nothing yet. `DWT->CYCCNT` and `-O2` numbers are Phase 8.

**Faults to expect, in the order they usually appear:**
`INVSTATE` UsageFault (T bit clear in the fake `xPSR`, or a *vector table entry*
with bit 0 clear - note the stacked `PC` is the opposite rule, see the design review)
-> HardFault from a garbage `PC` (frame word order wrong; count from the
*low* address: `R0` first, `xPSR` last) -> `INVPC` (EXC_RETURN clobbered, usually
by a non-naked handler or by using `LR` as scratch) -> silent corruption (saved
`R4-R11` on the MSP instead of the PSP - the *worst* one, because it works until it
doesn't). Capture the fault state, then `compare-sections` before believing it.

**Reading order:** Yiu ch. 8 (exceptions) and ch. 10 (the switch, "OS support
features") first; Samek lessons 22-23 (two-thread hand switch, then PendSV); the
ARMv7-M ARM B1.5 for the stacking rules when Yiu is ambiguous. **FreeRTOS `port.c`
only after the switch works.**

**Prep before touching the switcher:** none required. `printf` inside tasks is a
stack-budget decision, not a blocker; the `uart.c` rounding/asserts and the PLL are
explicitly after Phase 2.

### Phase 2 design review (Socratic Q&A, 2026-12-24)

**Decisions made**

- **Launch the first task via `SVC` (option b), not a null-check in PendSV.** The
  reason that holds: PendSV stays a plain save-then-restore with no first-run special
  case, and the exception return sets `SPSEL` for you - `CONTROL` is never written by
  hand. ("Synchronous" and "avoids saving main" were rejected as reasons: pending
  PendSV from thread mode is effectively synchronous too, and the hardware still stacks
  `main`'s 8 words on MSP at the `svc` either way.)
- **SVC handler:** entered from thread/MSP, so `LR` = `0xFFFFFFF9` at entry. It must
  load task 1's saved PSP, pop `R4-R11`, write PSP, **overwrite `LR` with `0xFFFFFFFD`**,
  `bx lr`. Forget the `LR` change and the hardware pops from MSP and resumes `main`.
- **Reclaim `main`'s dead MSP space at launch:** reset MSP to its reset value, read at
  runtime from **word 0 of the vector table** (via `SCB->VTOR`, or `0x08000000`). The
  MSP write and the `svc` must be **adjacent instructions in one asm sequence** - once
  MSP is back at the top, the `svc` frame lands on `main`'s frame, so no compiler code
  may run between them.
- **Handlers written as `naked` C functions with basic-asm bodies**, not a `.s` file.
  GCC only reliably supports *basic* asm in a naked function - no C statements, no
  extended-asm operands. Caveat: basic asm cannot use `offsetof` operands either, so
  Phase 3 still needs a convention for the TCB stack-pointer offset (FreeRTOS: the saved
  SP is the **first** TCB member, offset 0) plus a `_Static_assert(offsetof(...) == 0)`
  in the same TU. Naked C makes that assert *possible*; it doesn't make it unnecessary.
- **Kernel prefix: `m`** (see the API rule under "How to work with me"). Step 0 module
  is the port layer, `m_port.c` / `m_port.h`.
- **Task functions are application code**, not kernel code. The kernel receives a
  function pointer (and optionally an argument, via the forged `R0`).

**Facts established**

- **EXC_RETURN is a bit-field, not an address.** Bit 4 = no FP frame, bit 3 = return to
  thread, bit 2 = use PSP. `0xFFFFFFFD` in PendSV's `LR`. The `0xFFFFFFFx` range is
  non-executable, which is how the core recognises it on `bx lr` in handler mode.
- **Two different LRs.** The *stacked* `LR` (frame `+0x14` from `R0`) is the interrupted
  code's own LR. The *live* `LR` in the handler is EXC_RETURN. The forged frame's
  stacked `LR` points at a trap function, for a task that ever returns.
- **Opposite bit-0 rules:** vector table entries need bit 0 **set**; the stacked `PC`
  in a forged frame needs bit 0 **clear** (mask the function pointer). The T state on
  exception return comes from **xPSR bit 24**, not from `PC`. Real M4 silicon may
  tolerate bit 0 set in the stacked PC - which makes it a latent bug, not a safe one.
- **Tail-chaining:** SysTick returns with PendSV pending -> the core skips the
  unstack/restack and enters PendSV directly. Task A's hardware frame stays on PSP.
- **Why `R4-R11` sit below the hardware frame:** the hardware push happens first, so in
  a descending stack it lands higher. Restore runs in reverse: popping `R4-R11` first
  leaves PSP at `R0`, exactly where exception return expects it. `STMIA` for the save
  would write upward over the hardware frame.
- **Non-naked PendSV failure, concretely:** at `-O0` the prologue is `push {r7, lr}`
  onto MSP - task A's `R7`. The epilogue pops it *after* your asm loaded B's context, so
  B resumes with A's frame pointer and reads/writes **A's locals**. There is one
  register file; "the exception's R4" does not exist.
- **Why PendSV must be lowest priority (the correctness reason):** it can then only run
  when *no handler is active*. If it preempted an ISR, the live `R4-R11` would be the
  ISR's, and get saved as the task's context.
- **"Current" updated in PendSV.** Race-free *only while SysTick and PendSV share a
  priority* - neither can preempt the other. Phase 4 will tempt you to change that.
- **`svc` with PRIMASK set -> HardFault.** SVC is synchronous and cannot stay pending;
  with execution priority raised to 0, it escalates.
- **Calling C from PendSV (Phase 3):** `bl` overwrites `LR`, losing EXC_RETURN. Push
  `LR` paired with another register (why a pair: AAPCS stack alignment), and remember
  the callee may trash `R0-R3`/`R12` - including a PSP value held in `r0`.
- **Minimum Phase 2 RAM state:** two stack arrays, two saved-PSP words (outside the
  stacks), one "current" indicator (**watchpoint target**), one SysTick countdown for
  "every N ticks". Phase 3's TCB is these bundled into a struct.
- **Where asm is needed:** PendSV (all of it), SVC (all of it), and the MSP-reset+`svc`
  launch pair. *Not* needed: frame forging, arrays, pending PendSV (`SCB->ICSR`),
  priorities, reading vector word 0. CMSIS intrinsics (`__set_PSP` etc.) are fine in
  thread-mode C but do not rescue a handler - the compiler still owns every register
  between two calls.

**Startup and SysTick ownership - decided, except the tick hook (last bullet)**

- **Early-switch guard.** `systick_init()` runs at boot, so SysTick can pend PendSV
  before the `svc`. Re-enabling interrupts "just before `svc`" leaves a one-instruction
  window in which PendSV "saves" `main`'s registers to a garbage PSP into a task's slot.
  Options: (1) SysTick only pends PendSV once a "started" flag is set (set in the SVC
  handler), or (2) mask by *priority* with `BASEPRI` (masks 15, leaves SVC at 0 legal),
  cleared in the SVC handler before `bx lr` - FreeRTOS's approach, and it also solves
  the PRIMASK/`svc` problem. **Closed (2026-12-24):** init and start are one call and
  SysTick is enabled *inside the SVC handler*, so no tick can arrive before task 1
  runs - neither the flag nor `BASEPRI` is needed (see the SysTick-ownership notes).
- ~~**Who owns `SysTick_Handler`?**~~ **Decided (2026-12-24): the kernel owns it** -
  defines the handler, configures SysTick, and exports the tick count. Chosen partly
  because the misuse failure is *loud*: a user who also defines `SysTick_Handler` gets a
  `multiple definition` link error, whereas app-owned (user forgets to call the kernel)
  and renamed-handler (user forgets the mapping) both fail silently. **`delay_ticks()`
  becomes a consumer of the kernel's tick count.** Consequence: `systick.c` cannot stay
  as-is - its `SysTick_Handler` and `tick_count` have to move or go, which is a forced
  exception to "don't retrofit Phase 0-1 code yet" (fine - earlier-phase changes are
  OK as long as they're listed explicitly; see below). By the same loud-failure logic,
  `SVC_Handler`/`PendSV_Handler` use the CMSIS names directly.
  - **Decided: the kernel absorbs SysTick entirely; `systick.c` goes away.**
    One owner for `LOAD`/`VAL`/`CTRL`. Split ownership (driver configures, kernel
    handles) re-creates two bugs already paid for: Phase 1's `delay_ticks` re-running
    `systick_init` (resetting the timebase phase under every other consumer), and the
    "`CLKSOURCE` and reload are one decision in two places" trap - the kernel's assumed
    tick rate and the driver's `LOAD` could disagree with no error. A user should get
    a tick by adding the kernel + a config file, never by also wiring a timer driver.
    (FreeRTOS: the port sets up SysTick inside scheduler start; users never touch it.)
  - **Kernel settings live in a user-supplied config file** (decided). The kernel
    includes it; it never includes the kernel. Holds at least the tick rate and the
    core clock (FreeRTOS `configTICK_RATE_HZ` / `configCPU_CLOCK_HZ`) - the kernel
    must not include project-specific `clock.h` directly. **Name: `m_kernel_config.h`**
    - part of the API: every user must provide a file with exactly this name on their
    include path.
  - **Three states, not two - and both checks are needed** (decided: the check is
    about the kernel, not SysTick): (1) tick not running, (2) tick running, scheduler
    not started = boot, (3) scheduler running. They are distinct only if kernel
    *init* (tick starts) and *start* (first task launched) are separate calls.
    **Decided: init and start are ONE call; the tick starts at launch.** State 2 does
    not exist - two states: not started / running. Today no boot code calls
    `delay_ticks` anyway (its only caller is `main`'s blink loop, which becomes task
    code). Cost, accepted: a user's boot code gets no tick-based delay before start.
  - **"Same call" is necessary but not sufficient to remove the early-switch guard -
    *where* in that call SysTick is enabled decides it.** Enabled in thread-mode code
    before the `svc`: the first tick is a full period (~8000 cycles) away, so it is
    *probably* fine - but a user's higher-priority ISR running in that gap can stretch
    it past a tick, and "probably" is not a guarantee. Enabled **inside the SVC
    handler**: SVC runs at priority 0, so nothing at 15 (SysTick, PendSV) can run until
    it exception-returns into task 1. Guaranteed, and no guard needed. **Decided
    (2026-12-24): SysTick is enabled inside the SVC handler.** The early-switch guard
    open item is closed by this.
  - **Spin-delay legality is enforced by the API** (decided), not by a comment.
    **Mechanism: IPSR** (xPSR bits [8:0], the active exception number; CMSIS
    `__get_IPSR()`). IPSR == 0 means thread mode; once running, thread mode always
    means a task (`main` never resumes). Where `delay_ticks` stands now:
    - **before start:** no tick -> would spin forever -> trap.
    - **in any ISR:** SysTick is the *lowest* priority, so it can never preempt an ISR
      (equal priority doesn't preempt either) -> the tick never advances -> hang ->
      trap whenever IPSR != 0. (Corrects the Phase 1 note that called it "legal in
      ISRs".)
    - **in a task:** the only legal context left. Wasteful but harmless in Phases 2-3
      (preemption still switches away); a bug from Phase 4, when `m_task_delay`
      blocks instead. So the task-context trap can't go in until Phase 4 - Phase 2's
      tasks need it.
    - Net (decided): `delay_ticks` is a Phase 2-3 stopgap for task code, deleted in
      Phase 4 when `m_task_delay` replaces it. Traps before start and in ISRs now.
  - Still open: offer an app tick hook (FreeRTOS `vApplicationTickHook`) now or later.

**Earlier-phase changes forced by the decisions above** (all made in step 0; `-I` was not
needed while everything is in `src/`)

- `systick.c` / `systick.h`: handler, `tick_count`, init and priority setup move into
  the kernel; files deleted once empty.
- `TICK_RATE_HZ`: moves to the user config file. `MS_TO_TICKS` / `TICKS_TO_MS`: kernel
  public header, renamed under the prefix rule (macros are exported names too).
- `systick_get_tick_count()` -> a kernel `m_` tick getter.
- `is_systick_initialized()` -> replaced by the kernel-state check(s) above.
- `delay.c`: include the kernel header instead of `systick.h`, use the kernel tick
  getter and state check, trap before start and in ISRs (`IPSR != 0`). No task-context
  trap yet - Phase 2's tasks need `delay_ticks`.
- `main.c`: `systick_init()` call -> kernel init/start; recheck ordering vs
  `gpio_init_output` / `uart2_init`; the blink loop's `delay_ticks` becomes a question
  once tasks exist.
- `clock.h`: no change, but the user config (not the kernel) is what reads it.
- `Makefile`: new sources in `SRCS`; include path for the config file (`-I`).
- Untouched: `startup.s` (weak aliases already correct), `gpio.c`, `uart.c`, `linker.ld`.

**Header layout - decided (2026-12-24)**

| File | Included by | Contains |
|---|---|---|
| `m_kernel.h` (public) | user code | Only what users call: the start function, the tick getter, the ms/ticks macros. Later `m_task_create` and friends. |
| `m_port.h` (internal) | kernel `.c` files only | What the portable kernel needs from the port in Phase 3 (forge a frame, launch the first task), plus prototypes for the three handlers. |
| `m_kernel_config.h` | written *by* the user, included *by* the kernel | Settings: tick rate, core clock. |

The linker needs no declaration for the handlers, but `-Wmissing-prototypes` does, so
their prototypes go in `m_port.h`.

**The verification test for `R4-R11` (corrected)**

The `volatile`-local counter test does **not** prove `R4-R11`: at `-O0` locals live on
the task's stack via `R7`, so it proves separate stacks, PSP swap, and `PC`/`xPSR`/`R7`
restore - a switcher saving only `R7` would pass. The register test, GDB only, zero
firmware:

1. **Precondition:** `objdump` both task loops; confirm neither touches the registers
   under test. Otherwise the result means nothing.
2. Breakpoints on a line **inside each loop body** (file:line), not on the function
   name - entry runs once, and after the first switch a task resumes mid-loop.
3. Halt in A, `set` `R4-R6`/`R8-R11` to per-task patterns. **Disable A's breakpoint,
   enable B's**, continue - hitting B now *proves* a switch happened (otherwise A's
   breakpoint re-fires on the next iteration and the test passes trivially).
4. In B, set B's patterns; swap which breakpoint is enabled; continue; in A, check.
   Then check B the same way. Both directions.

**Build order - each step verifies before the next starts; `compare-sections`, then
`monitor reset halt`, first**

0. **Module layout.** Own module (port layer, `m` prefix), not `main.c`. Avoid
   standard-header names (newlib ships `sched.h`). Add to `SRCS`; `nm` for the symbols.
   A pure move with no behaviour change: the start call takes no tasks yet, enables
   SysTick from plain C and returns, so `main`'s blink loop still works as the test.
   The enable moves into the SVC handler at step 6.
1. **Priorities.** PendSV 15 explicitly. Verify bytes: `0xE000ED22` (PendSV) and
   `0xE000ED23` (SysTick) = `0xf0`, `0xE000ED1F` (SVC) = `0x00`.
2. **Stacks.** Two static arrays, `aligned(8)`, size a multiple of 8, compile-time
   asserts for both. 512 B each, no `printf` in tasks yet. Verify addresses in `nm`.
3. **Two task functions + a trap.** Visibly distinct (LD2 blink vs counter).
4. **Forge the frames.** `PC` bit 0 masked, `xPSR` = `0x01000000`, `LR` = trap,
   patterns elsewhere, saved PSP = top - 64. Verify **before any switching code
   exists**: break after forging, `x/16wx` each saved PSP, compare to the diagram.
5. **Launch task 1 alone.** SVC handler + MSP-reset/`svc` pair. Verify: task 1 runs, `$control` has SPSEL, `$sp == $psp`. The big
   milestone - proves frame layout and EXC_RETURN with nothing else in play.
6. **Start the tick inside the SVC handler**, before its `bx lr`, as decided above. This
   replaces the early-switch guard. Verify: task 1 still runs and the tick count advances.
7. **PendSV, triggered by hand.** Not wired to SysTick yet: from GDB set bit 28
   (`PENDSVSET`) of `ICSR` at `0xE000ED04`, `continue`. One switch at a time. Verify:
   watchpoint on "current" trips, `$lr` = `0xfffffffd` in PendSV, the incoming task
   resumes where it stopped.
8. **SysTick drives it.** Pend every N ticks; start N large (~500 ms) so it's visible.
9. **Prove "resumed exactly".** The `R4-R11` GDB test above, both counters monotonic
   over hundreds of switches, `CFSR`/`HFSR` = 0 after minutes.
10. **Write it up here.**

Usual sticking points: step 4 (word order), step 5 (`LR`, `INVSTATE`), step 7 (`R4-R11`
saved to MSP instead of PSP).

---

## Phase plan

`os_*` names in this table predate the `m_` prefix rule and are descriptive only:
`os_delay()` is `m_task_delay`, the others get `m_` names when they are designed.

| Phase | Content | Est. | Status |
|---|---|---|---|
| **0** | Toolchain, own startup/linker/Makefile, blinky on PA5, GDB, `printf` | weekend | ✅ **done** |
| **1** | SysTick at 1 kHz + tick counter, GPIO driver, `delay_ticks()` spinning on ticks | weekend | ✅ **done** (2026-09-10) |
| **2** | **The context switch.** Two hardcoded tasks alternating on SysTick. No scheduler, no priorities. Prove a task can be left mid-execution and resumed exactly | the hard part | ✅ **done** (2026-12-25) |
| **3** | Task Control Blocks, stack initialization, a real round-robin scheduler, `os_start()` | 1 wk | ← **next, after the PLL** |
| **4** | Task states (READY/RUNNING/BLOCKED/SUSPENDED), `os_delay()` that yields instead of spinning, fixed-priority preemption, `os_yield()` | 1–2 wk |
| **5** | Critical sections (nestable), counting semaphore, mutex with **priority inheritance** — implement the inversion bug first, observe it on a scope, then fix it | 1–2 wk |
| **6** | Fixed-size message queues, blocking send/receive with timeouts, ISR-safe variants using a deferred-yield flag | 1 wk |
| **7** | Stack overflow detection (paint `0xDEADBEEF`, check watermarks at switch), fault handlers that decode CFSR/HFSR, static allocation only, `assert` | — |
| **8** | **Prove it.** GPIO toggle on task entry/exit captured on a logic analyzer; context switch latency in cycles via `DWT->CYCCNT`; worst-case interrupt latency published in the README; demo app: sensor task → queue → processing task → UART task with a mutex-protected resource | — |

Realistic timeline: 8–12 weeks part-time, most of the pain concentrated in Phase 2.
Several days staring at a hard fault before the first switch works is normal.

**Scope discipline:** this is not a general-purpose RTOS. It is a *correct* one with a
small feature set and measured timing numbers. Four primitives plus a latency table
beats twenty half-tested APIs.

---

## Prerequisites being learned alongside

- **ARMv7-M programmer's model** — register set, MSP vs PSP, CONTROL register
  (nPRIV bit 0, SPSEL bit 1, FPCA bit 2), thread vs handler mode, privileged vs not
- **Exception model** — hardware auto-stacking of 8 words
  (`xPSR, PC, LR, R12, R3, R2, R1, R0`), EXC_RETURN values (`0xFFFFFFF9` = thread/MSP,
  `0xFFFFFFFD` = thread/PSP), tail-chaining, why PendSV exists
- **AAPCS** — R0–R3/R12 caller-saved (hardware handles), **R4–R11 callee-saved (the
  switcher handles)**, 8-byte stack alignment
- **NVIC and critical sections** — priority grouping, why SysTick and PendSV sit at
  *lowest* priority, `PRIMASK` (`cpsid i`/`cpsie i`) before `BASEPRI`, `DSB`/`ISB`
  placement
- **Toolchain** — linker scripts, `.data`/`.bss` init, vector table placement,
  `__attribute__((naked))`, inline asm, `volatile`
- **Concepts** — race conditions, priority inversion and inheritance, deadlock,
  reentrancy

### Reference documents

- **UM1724** — Nucleo-64 board user manual. Already read.
- **RM0365** — STM32F302 reference manual. The one to live in: RCC, GPIO, USART
  chapters. Search it, don't read it. Obtained. Table 41 is the vector table for
  this part — **not** Table 40.
- **Joseph Yiu, _The Definitive Guide to ARM Cortex-M3 and Cortex-M4 Processors_** —
  the exception model chapters.
- **ARMv7-M Architecture Reference Manual (DDI 0403)** — the authority when Yiu is
  ambiguous. Search only.
- **Miro Samek, "Modern Embedded Systems Programming" (YouTube)** — lessons ~22–27
  build essentially this kernel in public. Closest match to this project.
- **FreeRTOS `portable/GCC/ARM_CM4F/port.c` and `portmacro.h`** — read **after** the
  Phase 2 switcher works, not before, then diff approaches.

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
the project tree and that I'm not meant to learn from, plus edits to this file and `docs/phase-0-1-notes.md`.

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
don't retrofit it now, except for the step 0 changes listed in the Phase 2 design
review. Guide and review accordingly; for every new name, header and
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
  deliberately (see the Phase 2 design review). Decided: the kernel owns
  SysTick, SVC and PendSV.
- **Prefer API shapes whose misuse fails loudly** (link/compile error) over ones whose
  misuse fails silently. This is what decided SysTick ownership.