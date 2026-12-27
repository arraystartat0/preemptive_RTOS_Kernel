# Phase 0-1 notes

History of the finished phases: what was built, how each part was verified, and the traps
hit along the way. Moved unchanged out of [CLAUDE.md](../CLAUDE.md) on 2026-12-24.

This is a record, so parts of it describe code that Phase 2 replaces (`systick.c` goes
away, for one). Where it disagrees with CLAUDE.md, CLAUDE.md is current. "Phase 2 design
review" and "Debug-session facts" are sections in the [Phase 2 notes](phase-2-notes.md).
"SysTick facts", "openocd.cfg" and "Makefile" were moved to the end of this file on
2026-12-26.

---

### Done

- Board verified alive. LD2 responds to reset, so the target is powered, out of reset,
  and executing from flash.
- **SWD link confirmed working.** OpenOCD output:
  `STLINK V2J36M26 (API v2)`, target voltage 3.26 V, `SWD DPIDR 0x2ba01477`,
  `Cortex-M4 r0p1 processor detected`, GDB server on port 3333.
- Hardware debug resources: **6 breakpoints, 4 watchpoints.** This ceiling gets hit
  in Phase 2. A watchpoint on the current-task pointer is the most valuable debugging
  tool in this whole project.
- Read UM1724 (Nucleo-64 board user manual) end to end.
- Project folder `preemptive_rtos_kernel` created; `git init` done.
- Full toolchain (gcc, gdb, make, OpenOCD) installed and verified on PATH.
- **CMSIS headers extracted and verified.** Final layout:

  ```
  cmsis/Include/core_cm4.h                             (+ cmsis_gcc.h, others)
  cmsis/Device/ST/STM32F3xx/Include/stm32f302x8.h
  cmsis/Device/ST/STM32F3xx/Include/stm32f3xx.h
  cmsis/Device/ST/STM32F3xx/Include/system_stm32f3xx.h
  ```

  Pulled as individual files from `STMicroelectronics/cmsis-device-f3` (branch
  `master`, `Include/`) rather than via the Cube submodule dance. The Cube clone is
  no longer in the project directory.

  Verified by compiling a throwaway TU against the real CFLAGS — not by eyeballing
  the tree. It resolved `stm32f3xx.h`, dispatched on `-DSTM32F302x8`, accepted
  `RCC->AHBENR |= RCC_AHBENR_GPIOAEN` and `GPIOA->MODER`, resolved `USB_LP_IRQn`,
  and confirmed `__FPU_USED == 0`.

  Two traps hit on the way, worth not repeating:

  - **Grabbed `stm32f303x8.h` first.** Wrong chip, and it would have *seemed* fine
    for a while: `SysTick_IRQn`/`PendSV_IRQn` are core exceptions and identical, and
    `USART2_IRQn` happens to share a slot. The device IRQ lists diverge, though, so
    it would have detonated in Phase 4 when NVIC priorities start mattering.
    (Earlier versions of this note claimed "59 IRQ entries" and that slot 18 is
    `ADC1_IRQn` not `ADC1_2_IRQn` — both wrong, see the vector table facts below.)
  - **`system_stm32f3xx.h` is required even though `SystemInit` is never called.**
    `stm32f302x8.h` includes it unconditionally; without it the first compile dies.
    The *header* is all that's needed — ST's `system_stm32f3xx.c` from
    `Source/Templates/` was deliberately **not** kept, since it does full PLL setup
    and this project stays on default HSI until much later.
  - **RM0365 documents two different vector tables.** Table 40 is
    STM32F302x**B/C/D/E**; Table 41 is STM32F302x**6/8** — the Nucleo's part.
    Transcribing Table 40 would give TIM3/TIM4 at 29/30, SPI1 at 35, FMC at 48,
    UART4/5 at 52/53, DMA2 at 56–60 and `COMP1_2_` at 64, none of which exist on
    this chip. Same failure mode as the F303 header, from a different direction.

### Vector table facts (verified: RM0365 Table 41 vs `IRQn_Type` in `stm32f302x8.h`)

Positions agree exactly between the two sources.

| | |
|---|---|
| Core exceptions | 16 (indices 0–15) |
| Device IRQ slots | 82 (positions 0–81) |
| Named IRQs | 50 |
| Reserved slots | 32 |
| Last vector | position 81 (`FPU`) at offset `0x184` |
| **Full table** | **98 words = 392 bytes = `0x188`** |

Reserved (need `.word 0`): **29–30, 35, 43–50, 52–53, 55–63, 66–71, 77–80**.

Invariant to check work against: **enum value == table index − 16**. Spot checks:
`USART2_IRQn` = 38 lands at index 54; `FPU_IRQn` = 81 at index 97, the last entry.

Two transcription traps in Table 41 itself:

- **ST omitted the row for position 66.** The printed table jumps 65 → 67. It is
  reserved (CMSIS agrees). Copying row-by-row yields a 97-word table with
  everything after 65 shifted by one — silent, and only visible in Phase 4.
- **RM acronyms are not CMSIS symbol names.** Positions identical, labels differ:
  pos 2 `TAMPER_STAMP`/`TAMP_STAMP_IRQn`, 8 `EXTI2_TS`/`EXTI2_TSC_IRQn`,
  18 `ADC1_2`/`ADC1_IRQn`, 19 `CAN_TX`/`USB_HP_CAN_TX_IRQn`,
  20 `CAN_RX0`/`USB_LP_CAN_RX0_IRQn`. Use the **CMSIS** names, so that
  `NVIC_EnableIRQ(USART2_IRQn)` pairs with `USART2_IRQHandler`.

### Phase 0 — COMPLETE (verified on hardware, 2026-09-01)

Build, step, and print all work. `firmware.elf` is **5552 text / 96 data / 1368 bss**,
flashed and `** Verified OK **`.

| Criterion | Evidence |
|---|---|
| **Build** | `make` works; incremental; `-MMD` header tracking rebuilds only what changed; `make clean` idempotent; `make flash` programs and verifies |
| **Step** | GDB over OpenOCD: `break main`, `print/x golden_data` → `0xdeadbeef`, `print golden_bss` → `0` |
| **Print** | `printf("%d\r\n", counter)` streaming to COM3 at 115200 8N1 via the ST-LINK VCP |

The board blinks LD2 on PA5 at ~1.8 Hz (200,000-iteration `volatile` delay loop) while
printing an incrementing counter.

What `startup.s` contains and why, so it doesn't have to be re-derived:

- Vector table `g_pfnVectors`: **98 words / 392 bytes**, verified by `readelf`.
  Full 82-slot IRQ range with reserved slots as `.word 0`; each entry carries its
  position as a trailing comment. Generated from the `IRQn_Type` enum in
  `stm32f302x8.h` and then audited back against that enum entry-by-entry — all 98
  match. Position 66 (the row ST omitted from RM0365 Table 41) is reserved.
- **Self-checking length assertion** after the table: `.if .-g_pfnVectors != 392` /
  `.error` / `.endif`. `.` is the location counter, so `.-g_pfnVectors` is an
  assembly-time constant. Watched to both fire and pass. Reuse this technique for
  TCB size and stack alignment in Phases 3 and 7.
  Note it only checks *length* — a shifted-by-one table of the right size passes.
- `.data` copy and `.bss` zero loops both guard the zero-length case. The `.data`
  loop branches to its test (`b LoopCopyDataInit`); the `.bss` loop uses the other
  idiom — a `cmp`/`bcs BSSDone` guard ahead of the body. `bcs`/`bcc` are unsigned
  (`hs`/`lo`) because these are address comparisons; `blt` would be a latent bug.
- `HardFault_Handler` has its **own** weak body in its own section (`hardfault_loop`),
  not aliased to `Default_Handler`, so faults breakpoint distinctly. Its
  `.thumb_set` line is deleted — a symbol cannot be both label-defined and equated.
- MemManage/BusFault/UsageFault stay aliased on purpose: they are disabled in
  `SHCSR` at reset, so those faults escalate to HardFault. Split them in Phase 7
  when they get enabled.

**Naming rule, which differs across the table:** device IRQs (index ≥ 16) derive
their handler name from the enum — strip `_IRQn`, append `_IRQHandler`. Core
exceptions do **not**; those names are conventional and four of nine don't
correspond (`NonMaskableInt_IRQn`→`NMI_Handler`, `MemoryManagement_IRQn`→
`MemManage_Handler`, `SVCall_IRQn`→`SVC_Handler`, `DebugMonitor_IRQn`→
`DebugMon_Handler`). A misspelled handler in C is silent — the weak alias just
keeps winning. Check the `.map` if a handler never fires.

**Acceptance test for the startup code: PASSED.** Two globals in `main.c` —
`golden_data = 0xDEADBEEF` (lands in `.data`, exercises the copy loop) and
`golden_bss = 0` (lands in `.bss`, exercises the zero loop). Both read correctly in
GDB at a breakpoint on `main`.

The whole `.data` chain was also verified statically, without hardware, and that
technique is worth reusing: `readelf -l` showed the segment's **PhysAddr (LMA)
`0x0800028c`** matching `_sidata` exactly, and `xxd` on `firmware.bin` at offset
`0x28c` showed `efbeadde` — `0xDEADBEEF` physically present at the address the copy
loop reads from. Vector table decoded from `objdump -s -j .isr_vector`: word 0 =
`0x20004000` (`_estack`), word 1 = `0x08000239` (`Reset_Handler`, thumb bit set),
HardFault at a *different* address from the three aliased handlers, exactly as designed.

**A note on `= 0`:** a global explicitly initialized to zero lands in `.bss`, not
`.data` — the linker won't waste flash storing zeros. Getting this backwards voids
the acceptance test, because both variables end up in `.bss` and the copy loop is
never exercised.

### Phase 0 traps, so they aren't rediscovered

**Toolchain / build**

- **OpenOCD only auto-loads `openocd.cfg` when neither `-f` nor `-c` is given.** The
  `flash` recipe passes `-c "program ..."`, which suppresses that default. Without an
  explicit `-f openocd.cfg` you get `Error: Debug Adapter has to be specified`.
- **Make's recipe shell on Windows depends on PATH.** From PowerShell/cmd it uses
  `cmd.exe` and `rmdir /S /Q` works. From Git Bash it finds a Unix `rmdir`, `/S` and
  `/Q` become path arguments, the command fails, and the `-` prefix **silently
  swallows the error** — `make clean` appears to succeed and deletes nothing. Run
  `make` from PowerShell. (The `-` that makes a second `clean` safe is the same `-`
  that hides real failures. That's the trade.)
- `--specs=nano.specs --specs=nosys.specs` links fine **without** `-nostartfiles`. It
  emits ~5 linker warnings (`_close`/`_fstat`/`_isatty`/`_lseek`/`_read` "is not
  implemented and will always fail"). Harmless — libnosys stubs for syscalls nothing
  calls. `-Werror` lives in `CFLAGS`, not `LDFLAGS`, so they don't fail the build.
- `printf` costs **~4.6 KB**: 932 → 5552 bytes of text.

**C and compiler**

- `int(expr)` is C++ syntax. C spells a cast `(int)expr` — and `8000000 / 115200` is
  already integer division, constant-folded to `movs r2, #69`. No float, no runtime
  division. Note it *truncates*; for baud dividers where the fraction exceeds .5,
  round with `(num + den/2) / den`.
- **`printf` with no `%` conversion is rewritten by GCC into `puts`, even at `-O0`.**
  Verified in the disassembly. A literal-only `printf` therefore does not test the
  formatting engine at all.
- newlib's `printf` allocates a stdio buffer via `malloc`, and `nosys.specs`'s
  `_sbrk` always fails (`malloc`, `_malloc_r`, and `_sbrk` are all genuinely linked
  into the image). **`setvbuf(stdout, NULL, _IONBF, 0)` before any output** skips the
  allocation. Call it once, before any I/O on the stream — the C standard makes a
  later call undefined, so it must not live inside the loop.

**F3 register traps**

- **Three different buses in one file:** GPIO on `AHBENR`, USART2 on `APB1ENR`,
  USART1 on `APB2ENR`. Copying a USART1 example gets the clock line wrong.
- The F3 USART is the modern one: status is **`ISR`** (not `SR`), and transmit/receive
  are **separate `TDR`/`RDR`** (not one `DR`). F1/F4 tutorial code won't compile —
  which is the header telling the truth.
- **`BRR` holds USARTDIV directly** at OVER8=0 — no mantissa/fraction split. F1/F4
  code shifting by 4 is wrong here. 8 MHz / 115200 = **69** (`0x45`), actual 115942
  baud, +0.64%, well inside the ±2.5% a UART tolerates.
- The F302x8 has **no `USART2SW`** clock selector — `RCC_CFGR3` only has
  `USART1SW`. USART2/3 are hardwired to PCLK1. Larger F3 parts (302xC/xE) do have it,
  so tutorials may show a selector this silicon lacks.
- **AF numbers come from the datasheet's alternate-function table, not RM0365.** The
  RM documents the GPIO peripheral; the datasheet says which AF wires which pin to
  which peripheral on this package. PA2 → **AF7** for USART2_TX.
- Confirm the clock rather than inheriting it: `RCC->CFGR` reads `0x00000000`, so
  `SWS`=HSI, `HPRE`=÷1, `PPRE1`=÷1 → **PCLK1 = 8 MHz**. Read it with
  `print/x RCC->CFGR` in GDB or `mdw 0x40021004` from OpenOCD.

**CMSIS naming, two rules that caused real bugs**

- **Instance pointers carry the number; bit-mask macros do not.** `USART2->ISR` but
  `USART_ISR_TXE`; `GPIOA->MODER` but `GPIO_MODER_MODER5_Msk`. Register layouts are
  per-peripheral-*type*, so the masks are defined once for all instances.
- **`_0` / `_1` suffixes name which bit *of the field*, not the value.**
  `MODER5_0` is the field's low bit → writes `01` (output). `MODER5_1` is the high bit
  → writes `10` (alternate function). Four modes: `00` input, `01` output, `10`
  alternate function, `11` analog.
- `MODER`/`OSPEEDR`/`PUPDR` are 2 bits per pin (position = pin × 2); `OTYPER`/`IDR`/`ODR`
  are 1 bit; `AFR[]` is 4 bits (position = pin × 4), split `AFR[0]` = pins 0–7,
  `AFR[1]` = pins 8–15.

**The bug class `-Werror` cannot catch**

Two real ones happened, both valid C that compiled silently:

- `GPIOA->MODER /= (1 << Pos)` instead of `|=` — divides the register. Would have
  wiped bits 31:26, dropping PA13/PA14 (SWDIO/SWCLK) from alternate function to
  input, killing the debug port a few instructions into `main`.
- `USART2->CR2 |= USART_CR1_UE` — right bit, wrong register. `UE` never gets set, the
  USART stays off, and every other register looks perfect.

**Countermeasure: after configuring a peripheral, read the registers back in GDB and
compare against what you intended.** `print/x GPIOA->MODER` should be `0xa8000400`
after PA5 setup alone, `0xa8000420` once `uart2_init()` has also put PA2 in AF mode; `print/x USART2->CR1` should have bits 0 and 3 set. The compiler
cannot know which register you *meant* — only the silicon can tell you.

**Linker script**

- **`.isr_vector` must be the first output section in `SECTIONS`.** `.ARM.extab` and
  `.ARM` were briefly placed above it. Both were size 0, so `.isr_vector` still landed
  at `0x08000000` and everything worked — a latent landmine that detonates the moment
  unwind data appears (C++, `-funwind-tables`). Fixed; keep it first.

### Phase 1 step 1 - COMPLETE (verified on hardware, 2026-09-07)

SysTick at 1 kHz with a tick counter. `firmware.elf` is **5704 text / 96 data / 1368 bss**.

| Criterion | Evidence |
|---|---|
| Vector wired | `x/a 0x0800003c` -> `0x8000531 <SysTick_Handler>` - the weak alias lost |
| Reload correct | `objdump -d` on `systick_init` shows `movw r2, #7999` (`0x1f3f`) stored to `LOAD` |
| Registers | `LOAD` = `0x1f3f`, `CTRL` = `0x7`, priority byte at `0xE000ED23` = `0xf0` |
| Handler runs | `tick_count` advanced **60620** over a stopwatched 60 s |
| No faults | `CFSR` (`0xE000ED28`) = 0, `$sp` = `0x20003ff0` (16 B below `_estack`) |

**The clock tree is now derived, not hand-maintained.** `constants.h` is gone, replaced
by `clock.h`. Three *independent* inputs - `SYSCLK_HZ`, `HPRE_DIV`, `PPRE1_DIV` - and
everything else (`HCLK_HZ`, `PCLK1_HZ`, the SysTick reload, the UART `BRR`) derives by
division. Enabling the PLL later becomes a two-number edit instead of an archaeology
exercise. Ceilings are asserted (SYSCLK/HCLK <= 72 MHz, PCLK1 <= 36 MHz) and so is
exactness at **every** division node - if `SYSCLK % HPRE` truncates, `HCLK_HZ` is
already a lie and the tick assert below it validates that lie.

`PCLK2_HZ` was written first and deleted: it referenced an undefined `PPRE2_DIV` and
compiled cleanly **because nothing used it**. Macros are not evaluated until expanded,
so a broken one with zero consumers is invisible - same failure shape as the
`.isr_vector` ordering landmine. Either define it or delete it; never leave it
half-built. There is no APB2 consumer on this project yet.

### Phase 1 step 2 - COMPLETE (verified on hardware, 2026-09-08)

`delay_ticks()` in its own module (`delay.c` / `delay.h`). The magic `200000` is gone
from `main.c`; the blink is now `delay_ticks(MS_TO_TICKS(250))`.
`firmware.elf` is **5824 text / 96 data / 1368 bss**.

| Criterion | Evidence |
|---|---|
| In the image | `nm` -> `08000574 T delay_ticks`; text moved 5704 -> 5824 |
| Right instructions | `objdump -d`: `subs r3, r2, r3` (elapsed = now - start), `adds r3, #1` (boundary), `bcc` (unsigned), `bkpt 0x0000` |
| Wrap-safe | `set var 'systick.c'::tick_count = 0xFFFFFFF0` immediately before a 251-boundary wait; read back **235**. `0xFFFFFFF0 + 251 = 0x1000000EB`, mod 2^32 = `0xEB` = 235 - it rolled through zero *mid-delay* and still waited the full length |
| Guard fires | `set var SysTick->CTRL = 0` -> `is_systick_initialized()` returns `false` -> `call delay_ticks(10)` stops with `SIGTRAP` on the `__BKPT` |
| Live frame | Ctrl+C mid-delay: `ticks`=250, target=251, `start`=15563, `current`=15584, `elapsed`=21 |

Shape that survived review:

- Lives in **`delay.c`, not `systick.c`**. SysTick is the timer *driver*; a spin-delay
  is a *consumer* of the tick counter. `delay.c` knows only `systick_get_tick_count()` and
  `is_systick_initialized()` - never the reload value.
- **`delay_ticks` does not call `systick_init`.** An early version did, "in case it
  wasn't initialised yet". It re-ran init on *every* call, and `SysTick->VAL = 0`
  resets the *phase* of the global timebase each time, jittering every other consumer.
  It also **masked the missing boundary `+1`**, because a freshly-reset counter always
  puts the next tick a full period away. In Phase 3, a task calling that would reset
  SysTick out from under the scheduler.
- `ticks == 0` returns immediately, deliberately. `ticks == UINT32_MAX` still makes
  `ticks + 1` wrap to 0 and return instantly - known, unguarded, written down here.
- The init check reads **the hardware**, not a flag:
  `(CTRL & (ENABLE|TICKINT)) == (ENABLE|TICKINT)`. No RAM, no second source of truth,
  cannot be defeated by a linkage mistake. It answers "is SysTick *running*", which is
  weaker than "did `systick_init` run" - fine for now; note the gap.
- On failure it **traps** (`__BKPT(0)`), it does not return. A silent early return
  converts a visible hang into a wrong-timing bug, the hardest class to diagnose here.
  With no debugger attached, `BKPT` escalates to HardFault - which already has its own
  distinct handler from Phase 0, so it is loud either way.

### Phase 1 step 2 traps

**The one that cost the most time: a stale flash image.**

> **[Corrected 2026-12-25: the stale image was not the cause. `compare-sections` was.]**
> The same fault came back in Phase 2 with a matching image and the same
> `BFAR = 0x40480611`. `compare-sections` makes OpenOCD load a small checksum routine
> into RAM at `0x20000000` and run it on the target, and `stm32f3x.cfg` sets
> `-work-area-backup 0`, so the overwritten RAM is never restored. `0x40480609` is two
> Thumb instructions of that routine (`lsls r1, r1, #24` / `eors r0, r1`) sitting where
> `_impure_ptr` was; the bytes match the copy inside `openocd.exe` exactly. So the
> decode below was *right* and `_impure_ptr` really was corrupted. The watchpoint never
> tripped because the debugger did the write, not the CPU, and DWT only sees the CPU.
> `make flash` "fixed" it because it resets the chip, and startup recopies `.data`.
> **Rule: `monitor reset halt` after `compare-sections`, before `continue`.** Checking
> the image before a decode is still right. The original account follows.

A `printf` HardFault was decoded end to end. `HFSR = 0x40000000` (FORCED),
`CFSR = 0x8200` (BusFault: `PRECISERR` + `BFARVALID`), `BFAR = 0x40480611`, stacked PC
`0x0800075a` inside `iprintf`, which does `ldr r0, [r1]` from `0x20000010`
(`_impure_ptr`) and then `ldr r1, [r0, #8]`. `_impure_ptr` read `0x40480609`; BFAR was
exactly that + 8. Airtight - and **entirely fictional**. The board was running the
*previous* binary while the analysis ran against the new ELF. After `make && make
flash`, `compare-sections` matched, `HFSR` and `CFSR` both read `0`, and the fault
never recurred. A watchpoint on `0x20000010` never tripped, which was the first real
clue that the story was wrong.

GDB had been saying so the whole time: **"Source file is more recent than executable."**

> **Rule: `compare-sections` clean before decoding anything.** A fault decode against a
> mismatched image is not weaker evidence, it is *fabricated* evidence - internally
> self-consistent, which is exactly why it convinces.

The flash-side check that proved the build was fine is worth reusing: `readelf -l` gave
the `.data` LMA (`PhysAddr 0x080016c0`), and
`od -A x -t x4 -j 0x16c0 -N 0x60 build/firmware.bin` showed `20000014` at LMA+0x10 -
the correct `_impure_ptr` value physically present in flash. Same family as the Phase 0
`0xDEADBEEF` LMA check.

**`static` in a header - both failure modes, one after the other.**

- `static bool systick_initialized = false;` in `systick.h` gives **every including TU
  its own private copy**. `systick.c` set its copy; `delay.c` read its own, forever
  false. No linker error. It surfaced only as `-Werror=unused-variable` in `main.c` -
  a *symptom*, not the disease. Silence that warning and it builds clean and is
  silently broken.
- The "fix" was `volatile uint32_t tick_count = 0;` in `systick.h` - a *definition*
  with external linkage in a header, so three TUs each defined it:
  `multiple definition of 'tick_count'`. The linker catches this one.

**Only one of the two is detectable**, from the same root cause: a header must
*declare*, never *define*. The correct shape was already in the file - object `static`
in the `.c`, accessor in the `.h`, exactly like `tick_count` / `systick_get_tick_count`.

**`_Static_assert` is compile-time and cannot see runtime state.**

`if (!initialized) { _Static_assert(false, "..."); }` fails the build unconditionally.
The `if` is irrelevant - the compiler never "reaches" anything, it evaluates the assert
while parsing. `_Static_assert` takes a *constant expression*; a variable's value never
is one. The names are the trap: `_Static_assert` is compile-time, `assert()` from
`<assert.h>` is **runtime**. Newlib's `assert` is unusable here anyway - it calls
`abort()`, a nosys stub. Runtime traps use `__BKPT` until Phase 7 builds a real one.

**Test for which phase a check belongs to:** could the answer differ between two runs
of the same binary? `HCLK_HZ % TICK_RATE_HZ` - no, compile time. "Has `systick_init`
been called?" - yes, runtime.

**`&&` where `&` was meant, plus C's precedence wart.**

`return (CTRL && (MASK) == (MASK));` - `==` binds tighter than `&&`, so it parses as
`CTRL && (MASK == MASK)`, i.e. `CTRL != 0`. The mask comparison is a tautology and
vanishes. It *worked by accident* (`CTRL` is 0 at reset, 7 after init) and would have
failed the day `CTRL` held ENABLE without TICKINT - precisely the case the check exists
to catch. No warning: `-Wall -Wextra` does not flag comparing two identical constant
macro expansions.

Changing `&&` to `&` then tripped `-Werror=parentheses`, because **`&` has *lower*
precedence than `==`** in C. `CTRL & MASK == MASK` is `CTRL & (MASK == MASK)` =
`CTRL & 1`. It must be `(CTRL & MASK) == MASK`. Note the asymmetry: with `&&` the bug
was invisible; with `&` GCC has a dedicated warning for it. Third entry in the
precedence family, after `+ 999U / 1000U`.

**Time was spent debugging a file no compiler had ever seen.** `delay.c` (then
`time.c`) was not in `SRCS`. Later it *was* in `SRCS` and compiled, but `main.c` never
called it, so `-ffunction-sections -Wl,--gc-sections` stripped it and the text size
stayed byte-identical at 5704. **`nm` the ELF for the symbol, and watch the size move.**
A green `make` still proves nothing.

**`time.c` was renamed to `delay.c`** before it could bite. `<time.h>` is a standard
header; a `src/time.h` collides the moment `-Isrc` is added - which is exactly what
Phase 3's `src/kernel/` will require. Harmless now, silent, detonates later: the same
shape as the `.isr_vector` ordering landmine.

### PLL: investigated, deliberately deferred until after Phase 2

- On the F302x8, `PLLSRC` is a **one-bit** field - HSI/2 or HSE/PREDIV. There is no way
  to feed HSI to the PLL undivided. `PLLMUL` maxes at x16, so **8 / 2 x 16 = 64 MHz is
  the ceiling reachable from HSI**; 72 MHz requires HSE. Larger F3 parts have a 2-bit
  `PLLSRC` with an `HSI/PREDIV` option this silicon lacks - same trap shape as the
  missing `USART2SW`.
- **`HPRE` skips 32.** Legal divisors are 1, 2, 4, 8, 16, **64**, 128, 256, 512
  (`RCC_CFGR_HPRE_DIV16` = `0xB0` jumps straight to `DIV64` = `0xC0`). A power-of-two
  assert would wave 32 through. `PPRE1`/`PPRE2` stop at 16.
- **APB1 maxes at 36 MHz**, so a 64 MHz SYSCLK forces `PPRE1 = /2` and PCLK1 becomes
  32 MHz. `BRR` derives from **PCLK1**, not SYSCLK - this is the classic "UART prints
  garbage after enabling the PLL" bug.
- **Timers on APB1 are clocked at PCLK1 x 2 whenever `PPRE1 != 1`.** An easy 2x error
  if a general-purpose timer is ever used for measurement. `DWT->CYCCNT` counts the
  core clock and sidesteps it - the right instrument for Phase 8 latency numbers.
- Order is mandatory: flash latency (0 WS <=24 MHz, 1 WS <=48, 2 WS <=72) -> `PLLON` ->
  poll `PLLRDY` -> switch `SW` -> poll `SWS` to confirm.
- **Deferred on purpose.** Nothing in Phases 1-3 is clock-bound (a 1 ms tick is 8000
  cycles; a context switch is low hundreds). Changing the clock risks the UART, which
  is the primary observability channel, immediately before the hardest debugging in
  the project. The switcher is clock-independent, so there is no rework penalty for
  waiting. Do it as a standalone task **between Phase 2 and Phase 3**.
- **NUCLEO-64 HSE caveat:** the X3 crystal footprint ships **unpopulated**; HSE is fed
  from the ST-LINK's MCO by default. Check UM1724 6.7 before planning around it.

### PLL to 64 MHz - COMPLETE (verified on hardware, 2026-12-26)

**Built**

- `uart.c`: `BRR` rounds to nearest, with three `_Static_assert`s (fits 16 bits, at least
  16, achieved baud within 2%). Each was seen to fire, with `BAUD_RATE` at 100, 1000000 and
  484848.
- `clock.c`: `clock_init()`, called from `main()` before any peripheral setup. In order:
  flash latency, `PPRE1`, `PLLSRC` and `PLLMUL`, `PLLON`, then `SW`.
- `clock.h`: `SYSCLK_HZ` = 64000000, `PPRE1_DIV` = 2. No kernel code changed.

**Read back in GDB, stopped at `blink`**

| Register | Value |
|---|---|
| `RCC->CFGR` | `0x0038040A` |
| `FLASH->ACR` | `0x32` |
| `RCC->CR & 0x03000000` | `0x03000000` (`PLLON`, `PLLRDY`) |
| `USART2->BRR` | 278 |
| `SysTick->LOAD` | 63999 |

Serial output and the LED were normal afterwards.

**Traps**

- **CMSIS value constants are already shifted.** `RCC_CFGR_PPRE1_DIV2 << 8` is `0x40000`,
  the lowest bit of `PLLMUL`: APB1 stays undivided and the multiplier becomes x3.
- **`FLASH_ACR_LATENCY_1` is 2 wait states.** The suffix is a bit number, not a value.
- **`&= MASK` without the `~` keeps only that field.** On `SW` it wipes `PPRE1`, leaving
  APB1 at 64 MHz. It compiles.
- **A masked single bit is 0 or its bit value, never 1.** Compare `PLLRDY` with 0.
- **An inverted `PLLRDY` loop may go unnoticed**, because the `SWS` loop after it can end up
  doing the waiting.
- **Runtime `assert()` is wrong for the baud checks.** It reports through the UART being set
  up, and a value read back from `BRR` has already lost its upper bits.
- **The asserts only check what `clock.h` claims.** They can't tell whether the registers
  match it.
- **`monitor reset init` sets up this same PLL from OpenOCD**, hiding broken clock code. Use
  `reset halt`.

### ms <-> ticks: option B (public APIs take ticks)

Chosen shape: `MS_TO_TICKS` is public and applied **at the call site** -
`delay_ticks(MS_TO_TICKS(250))`. Same as FreeRTOS's `pdMS_TO_TICKS`, which matters
because the Phase 5 plan is to diff against their port. The verbosity is the feature:
it keeps the quantisation visible instead of letting callers assume 1 tick = 1 ms.

- **`MS_TO_TICKS` rounds UP; `TICKS_TO_MS` truncates.** A delay promises "*at least*
  this long" - truncation at 100 Hz turns a 5 ms delay into 0 ticks, i.e. a task that
  never yields. A *measurement* must not round up, or it systematically overstates.
- Ceiling idiom: add **D - 1** to the numerator before dividing by D. Written as
  `MS_PER_SECOND - 1U`, not a literal `999U`, so it tracks the divisor. It is the
  largest addend that cannot carry a zero remainder and the smallest that carries
  every nonzero one - `+1000` breaks exact multiples, `+0` truncates sub-tick delays.
- **`MS_PER_SECOND` is named separately from `TICK_RATE_HZ`.** Both are 1000 today and
  mean entirely unrelated things (ms/s, an SI fact, vs ticks/s, a policy choice that
  will change). Units: `[ms] x [ticks/s] / [ms/s] = [ticks]`.
- Overflow: the multiply happens first, capping `ms` at `(0xFFFFFFFF - 999) / 1000` =
  **4294966**. Not runtime-checkable - an overflow has already wrapped by the time you
  could inspect the result.
- Reasons `TICK_RATE_HZ` will actually change: tick overhead (a 200-cycle scheduler
  pass is 2.5% of the CPU at 8 MHz), or finer resolution for the Phase 8 demo.

### The bug class `-Werror` cannot catch - macro arithmetic (Phase 1 additions)

**Three** silently-wrong values in one file, all valid C:

- **`%` typed where `/` was meant** in the reload value. `8000000 % 1000` is 0, then
  unsigned `0 - 1` wraps to `0xFFFFFFFF`. `LOAD` keeps 24 bits -> `0xFFFFFF` -> a
  **2.097 s** tick period, 2097x too slow. Confirmed via `objdump`:
  `mov.w r2, #4294967295`.
- **The assert that would have caught it had been disarmed** in the same edit -
  swapped from `<= 0xFFFFFF` to `!= 0`, which passes on `0xFFFFFFFF`, while its
  message still read `"exceeds 24 bits"`.
- **Precedence.** `(((ms) * TICK_RATE_HZ) + 999U / 1000U)` - `/` binds tighter than
  `+`, so it parses as `(ms * RATE) + 0`. The unit conversion vanished entirely and
  **`make` still passed**, because nothing in `src/` calls the macro.

Rules that came out of it:

- **An assert and the value it guards must be edited independently.** Change both in
  one motion and you have written one thing twice, not two things that cross-check.
- **An assert whose condition and message disagree is worse than no assert** - it
  reads like coverage. Believe neither half when they drift.
- **Failure modes are additive, not alternatives.** The reload needs `!= 0` *and*
  `<= 0xFFFFFF` *and* exactness. Trading one for another was done twice.
- Parenthesize every macro body **as a whole**, and every operand. The preprocessor
  pastes text; C's precedence rules then apply to the result, not to what you meant.
- **A green `make` proves nothing about code with no callers.**

### Phase 1 step 3 - COMPLETE (verified on hardware, 2026-09-10) -> **Phase 1 is done**

GPIO driver in `gpio.c` / `gpio.h`. `main.c` no longer touches `MODER` or `ODR` at all
(grep is clean) - PA5 goes through `gpio_init_output(GPIOA, 5)` and
`gpio_write_pin(GPIOA, 5, GPIO_HIGH | GPIO_LOW)`. LD2 blinks through the driver.
`firmware.elf` is **6200 text / 96 data / 1368 bss**.

Shape that shipped:

- Two public functions, `gpio_init_output(port, pin)` and
  `gpio_write_pin(port, pin, state)`. **`pin` is an index 0-15, not a mask** - the
  header says so twice, because it is the obvious call-site mistake. `state` is a
  `GPIO_state` enum (`GPIO_HIGH` / `GPIO_LOW`), not a bare int.
- **Writes are single stores: `BSRR` to set, `BRR` to clear.** No read-modify-write
  window. The F3 GPIO has a dedicated 16-bit `BRR`; F4 does not (it clears via
  `BSRR[31:16]`). Either works here - the property that matters is that *neither reads
  the register first*. This is what Phase 4 leans on.
- **Init is still RMW** on `MODER` / `OSPEEDR` / `PUPDR` / `OTYPER` (clear the field,
  then set it). Fine at boot, **not** preemption-safe: two tasks initialising pins on
  the same port concurrently is a real race. Known, unguarded, written down - Phase 5's
  critical section is the fix, not a rewrite.
- Port -> `AHBENR` bit mapping is a `static` lookup (`gpio_clock_mask`) over the ports
  this package actually has (A, B, C, D, F - no E on the F302x8). Unknown port and
  out-of-range pin both hit `__BKPT(0)` + spin, same trap-don't-return policy as
  `delay_ticks`. The pin check runs in *both* public functions.
- `__DSB()` after the clock enable, before the first register write to the port.
  Cheap insurance against the enable not having landed by the next store.
- `gpio_init_output(GPIOA, 5)` runs **before** `uart2_init()`; there is an ordering
  comment in `main.c`. `uart2_init` still does its own PA2 setup - that has not moved
  behind the driver, deliberately: the driver has no "alternate function" mode yet and
  Phase 2 does not need one.

Two `TODO`s left in `gpio.c` on purpose: one to re-derive the `MODER` clear/set
arithmetic (answered under "CMSIS naming" in the Phase 0 traps - `_0`/`_1` name bits of
the field, 2 bits per pin, position = pin x 2), and one to bump `OSPEEDR` for PA5
before the Phase 8 logic-analyser capture.

Closed since:

- ~~**`get_tick_count` breaks the module-prefix pattern.**~~ Renamed to
  `systick_get_tick_count`. Done.

---

## Step lists as completed

~~1. Finish extracting CMSIS headers; move the Cube clone out; `git init`.~~ Done.
~~2. Read ST's `startup_stm32f302x8.s` and a reference `.ld`.~~ Done.
~~3. Write `linker.ld`.~~ Done — details below kept for reference:
   - `MEMORY`: FLASH `0x08000000` len 64K, RAM `0x20000000` len 16K
   - `.isr_vector` **first** in FLASH — the chip fetches its initial SP from
     `0x08000000` and its reset vector from `0x08000004` before executing anything
   - `.text`, `.rodata` in FLASH
   - `.data` with `>RAM AT >FLASH` — two addresses for one section, the concept that
     makes linker scripts click. Export `_sidata`, `_sdata`, `_edata`
   - `.bss` bracketed by `_sbss`, `_ebss`
   - `_estack` at `0x20004000` (top of RAM)
   - `. = ALIGN(4);` around `.data` and `.bss` — startup copies word-at-a-time
~~4. Write `src/startup.s`.~~ Done — see the Phase 0 section above for what it
   contains. Now at `src/startup.s`. No `SystemInit` call; clock setup comes later.
~~5. Write `src/main.c`: GPIOA clock on **AHBENR**, PA5 output via `MODER`, toggle
   `ODR` in a `volatile`-counter delay loop.~~ Done.
~~6. `make`, then `make flash`.~~ Done — ST's demo firmware is gone.
~~7. Connect GDB through OpenOCD, step through `main`.~~ Done — acceptance test passed.
~~8. Retarget `_write()` to USART2, get `printf` out the VCP.~~ Done.

**Steps 6–8 (build, step, print) were Phase 0. All three work. → Phase 1.**

### Phase 1, in order

~~1. **SysTick at 1 kHz** with a `volatile` tick counter.~~ **Done - verified on
   hardware.** Note the `.map` alone only proves the symbol *exists*; to prove the
   table *points at it*, read slot 15 (exception number 15 -> byte offset `0x3C`) with
   `x/a 0x0800003c`. Expect an **odd** address - bit 0 is the T-bit, and an even
   vector entry takes a UsageFault/`INVSTATE` that escalates to HardFault.
~~2. **`delay_ticks()`** spinning on the tick counter. Deletes the magic `200000`.
   Named for its unit, not `delay_ms` - under option B it takes ticks.~~ **Done -
   verified on hardware.** Kept its unit suffix deliberately: the name is the only
   place the unit is recorded, and Phase 4 adds a *blocking* `m_task_delay` that must stay
   visibly different at every call site - the distinct name is what makes the audit
   greppable. Where it is legal from Phase 2 on: task code only, and only until Phase 4
   deletes it. Never in an ISR (SysTick is the lowest priority, so the tick cannot
   advance there - a hang) and not before kernel start (no tick yet). See the Phase 2
   design review.
~~3. **A GPIO driver** — the `set_pin(port, pin, state)` layer. Use `BSRR`, not `ODR`:
   `BSRR` does set and clear as single writes with no read-modify-write window, which
   stops mattering as style and starts mattering as correctness in Phase 4 when a
   preemption can land mid-RMW.~~ **Done - verified on hardware.** Shipped as
   `gpio_write_pin`, writing `BSRR` / `BRR`. See the Phase 1 step 3 section.

Do not derive the SysTick reload value from `SystemCoreClock` — see the note in
"Phase 1 step 3" above about why that link-errors, and why the fix is not ST's file.

**Phase 1 complete (2026-09-10). → Phase 2.**

---

## Reference sections moved later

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
