# Development guide

Toolchain setup, debugging, and the STM32F3 details that cost time. For what the kernel is
and how to use it, see the [README](../README.md).

---

## Hardware

| | |
|---|---|
| Board | NUCLEO-F302R8 (MB1136) |
| MCU | STM32F302R8T6 — Cortex-M4F, 72 MHz max, 64 KB flash, 16 KB SRAM |
| Clock | 64 MHz from the PLL (HSI/2 × 16), APB1 at 32 MHz. Set by `clock_init()`; the chip resets to HSI, 8 MHz |
| Debug probe | On-board ST-LINK/V2-1 over SWD |
| User LED | LD2 on PA5 |
| User button | B1 on PC13 |
| Virtual COM port | USART2 on PA2 (TX) / PA3 (RX), through ST-LINK, 115200 8N1 |

16 KB of SRAM is the binding constraint. At 512 B–1 KB per task stack that is a
comfortable 6–8 tasks, with no room to be careless.

Debug resources: 6 hardware breakpoints, 4 watchpoints.

---

## Toolchain

Everything below is on PATH and verified working.

| Tool | Version | Notes |
|---|---|---|
| `arm-none-eabi-gcc` | 15.2.Rel1 (GCC 15.2.1) | Arm GNU Toolchain, Dec 2025 |
| `arm-none-eabi-gdb` | 16.3.90.20250906-git | ships alongside gcc |
| OpenOCD | xPack 0.12.0+dev-02228-ge5888bda3 | installed via `xpm install --global @xpack-dev-tools/openocd@latest` |
| GNU Make | 4.4.1 | `winget install ezwinports.make` |

Host is Windows. Make runs its recipes through `cmd.exe`, so recipes use `del /Q` and
`rmdir /S /Q` rather than `rm -rf`.

### Toolchain gotchas worth knowing

- **GCC 15 defaults to `-std=gnu23`.** The build pins `-std=gnu11` on purpose.
- **GCC 14+ turned implicit function declarations, int-to-pointer conversion, and
  incompatible pointer types into hard errors.** Copy-pasted startup code from older
  tutorials will not build. The errors are correct; that code was always wrong.
- **Modern binutils warns about RWX segments.** Harmless on a Cortex-M with no MMU,
  silenced with `-Wl,--no-warn-rwx-segments`.
- **The OpenOCD install path contains its version number.** A future `xpm install` will
  silently break PATH.

### Build flags, and why

`-O0 -g3` — at higher optimization levels GDB lies about variable values, and this
project lives in GDB.

`-Werror` from day one — an ignored warning in a context switcher is a hard fault three
weeks later.

`-mfloat-abi=soft` — the M4 has an FPU, but floating-point context save (lazy stacking,
S16–S31, the FP bit in `EXC_RETURN`) is a second hard problem stacked on the first. It
gets added deliberately, after Phase 7.

`--specs=nano.specs --specs=nosys.specs` plus a hand-written `_write()` — this replaced
`-nostdlib` once `printf` was wanted. `printf` costs about 4.6 KB of text. Call
`setvbuf(stdout, NULL, _IONBF, 0)` once before any output: newlib otherwise allocates a
stdio buffer through `malloc`, and libnosys's `_sbrk` always fails.

Header dependency tracking is on (`-MMD -MP`), so editing a header rebuilds exactly what
included it.

---

## Build, flash, debug

```
make                 # -> build/firmware.elf, build/firmware.bin, size report
make flash           # program, verify, and reset via OpenOCD
make clean
```

Debug session, two terminals:

```
openocd                                    # reads ./openocd.cfg, GDB server on :3333
arm-none-eabi-gdb build/firmware.elf       # then: target extended-remote localhost:3333
```

`openocd.cfg` selects the ST-LINK interface, SWD transport, and the `stm32f3x` target,
then asks for 1 MHz on SWCLK — comfortably under the F_cpu/6 ceiling at 8 MHz HSI, the speed after a reset. The
ST-LINK only offers fixed divisors, so it clamps to 950 kHz and says so twice on every
connection. Cosmetic.

Note that OpenOCD only auto-loads `./openocd.cfg` when invoked with **neither** `-f` nor
`-c`. The `make flash` recipe passes `-c "program ..."`, so it must also pass
`-f openocd.cfg` explicitly or it has no adapter driver.

**Start every debug session with these, in this order, once connected:**

```
compare-sections
monitor reset halt
```

`compare-sections` checks that the board is running the binary GDB has loaded. If any
section mismatches, reflash before believing anything else you read.

**The reset afterwards is not optional.** To compute the checksums, OpenOCD loads a small
routine into RAM at `0x20000000` and does not restore what was there (`stm32f3x.cfg` sets
`-work-area-backup 0`). That overwrites `.data`. Type `continue` without resetting and the
next `printf` HardFaults on a corrupted pointer, with `BFAR = 0x40480611`. The reset makes
the startup code copy `.data` again.

- **Decoding a real fault?** Read the fault registers, stack frame and RAM *first*. Both
  commands destroy that evidence.
- **Everything matches except `.data`?** GDB is not connected to the board and is comparing
  the file with itself. Run `target extended-remote localhost:3333` first.

---

## CMSIS headers

CMSIS headers are vendored as individual files from
[STMicroelectronics/cmsis-device-f3](https://github.com/STMicroelectronics/cmsis-device-f3)
(`Include/`, branch `master`) plus ARM's CMSIS Core. Only the headers — ST's
`system_stm32f3xx.c` is deliberately **not** included, since it performs full PLL setup,
which this project does by hand in `src/clock.c`. `system_stm32f3xx.h` is still required:
`stm32f302x8.h` includes it unconditionally.

Using CMSIS headers for register definitions is not a shortcut being taken. Everything
above the register map — startup, linker script, scheduler, switcher — is written by hand.

---

## F3-specific notes

- **GPIO ports are on AHB, not APB2.** It is `RCC->AHBENR |= RCC_AHBENR_GPIOAEN`. Nearly
  every STM32 tutorial online targets F1/F4 and says `APB2ENR`. This is the single most
  common wasted hour on this chip.
- **`stm32f303x8.h` is not a substitute for `stm32f302x8.h`.** It looks fine at first —
  `SysTick_IRQn` and `PendSV_IRQn` are core exceptions and identical, and `USART2_IRQn`
  happens to share a slot — but the device IRQ lists diverge. It detonates in Phase 4,
  when NVIC priorities start mattering.
- **RM0365 documents two different vector tables.** Table 40 is STM32F302x**B/C/D/E**;
  Table 41 is STM32F302x**6/8**, the Nucleo's part. Transcribing Table 40 gives you
  peripherals this silicon does not have. Verified figures for F302x8: 16 core
  exceptions + **82 device IRQ slots** (50 named, 32 reserved), last vector at position
  81, **98 words / 392 bytes** total. Invariant to check work against: *enum value ==
  table index − 16*.
- **ST omitted the row for position 66 from Table 41** — the printed table jumps 65 → 67.
  It is reserved. Copying row-by-row yields a 97-word table with everything after 65
  shifted by one: silent, and only visible once NVIC priorities matter.
- **RM acronyms are not CMSIS symbol names.** Positions are identical, labels are not
  (`TAMPER_STAMP` vs `TAMP_STAMP_IRQn`, `CAN_TX` vs `USB_HP_CAN_TX_IRQn`, …). Use the
  CMSIS names so `NVIC_EnableIRQ(USART2_IRQn)` pairs with `USART2_IRQHandler`.
- **The F3 USART is the modern one.** Status is `ISR`, not `SR`, and transmit/receive are
  separate `TDR`/`RDR`, not one `DR`. `BRR` holds USARTDIV **directly** at `OVER8 = 0` —
  no mantissa/fraction split, so F1/F4 code that shifts by 4 is wrong here. Also note
  three different buses in one file: GPIO on `AHBENR`, USART2 on `APB1ENR`, USART1 on
  `APB2ENR`.
- **Instance pointers carry the number; bit-mask macros do not.** `USART2->ISR` but
  `USART_ISR_TXE`. And `_0`/`_1` suffixes name which bit *of the field*, not the value —
  `MODER5_0` writes `01` (output), `MODER5_1` writes `10` (alternate function).
- **SysTick is ARM's, not ST's.** It lives in the System Control Space at `0xE000E010`,
  is documented in **PM0214** rather than RM0365, comes from `core_cm4.h` rather than the
  device header, and has no RCC enable bit. Period is `LOAD + 1` cycles. It also stops
  counting while the core is halted in debug — so a frozen `VAL` at a breakpoint is
  expected, and tick-based intervals measured across a halt undercount.
- **64 MHz is the PLL ceiling from HSI on this part.** `PLLSRC` is a one-bit field
  (HSI/2 or HSE/PREDIV) and `PLLMUL` maxes at ×16, so 72 MHz requires HSE — and the
  NUCLEO-64's X3 crystal footprint ships unpopulated. `HPRE` also skips 32 (…16, **64**,
  128…), so a power-of-two assert would wave an illegal divisor through.
- **Use `monitor reset halt`, never `monitor reset init`.** OpenOCD's `stm32f3x.cfg` sets up
  this same 64 MHz PLL itself on `reset init`, so broken clock code can look like it works.

---

## References

- **RM0365** — STM32F302 reference manual. RCC, GPIO, USART chapters. Search it, don't read it. Table 41 is this part's vector table, **not** Table 40.
- **PM0214** — STM32 Cortex-M4 programming manual. SysTick, NVIC, SCB — the things RM0365 does not document because they are ARM's, not ST's.
- **UM1724** — Nucleo-64 board user manual.
- **STM32F302R8 datasheet** — the alternate-function tables. Which AF wires which pin to which peripheral is a package fact, not in the RM. PA2 → AF7 for USART2_TX.
- **DDI 0403** — ARMv7-M Architecture Reference Manual. The authority. Search only.
- Joseph Yiu, *The Definitive Guide to ARM Cortex-M3 and Cortex-M4 Processors* — the exception model chapters.
- Miro Samek, *Modern Embedded Systems Programming* (YouTube), lessons ~22–27.
- FreeRTOS `portable/GCC/ARM_CM4F/port.c` — to compare with this kernel's switcher, now that it works.
