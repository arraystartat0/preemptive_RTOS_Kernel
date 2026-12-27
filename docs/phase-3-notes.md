# Phase 3 notes

How Task Control Blocks and the round-robin scheduler were built, how each stage was checked,
and the mistakes made along the way. This is a record: where it disagrees with
[CLAUDE.md](../CLAUDE.md), CLAUDE.md is current.

---

## What was built

| Stage | Change |
|---|---|
| 1 | `m_tcb_t`, with `saved_sp` as its only member, and `tcbs[]` in place of `task_stack_pointers[]`. The handlers' instructions didn't change. |
| 2a | PendSV calls `select_next_task()` in C instead of flipping the index with `eor` |
| 2b | `current_tcb`, a pointer, in place of `current_task_index` |
| 3 | `M_MAX_TASKS` in `m_kernel_config.h`, any number of tasks up to that, and a third demo task |

## Decisions

- **`saved_sp` comes first**, pinned by an `offsetof` assert. The TCB's address is then also
  the address of the saved SP, so the assembly needs no offset.
- **Stacks stay in their own array.** Stacks grow downwards, so a stack placed straight after
  `saved_sp` in the TCB would overwrite it on overflow.
- **A pointer, not an index.** `lsl #2` assumed a 4-byte TCB. A second member would have
  broken it with no error. The compiler does the pointer arithmetic in C, so it follows
  `sizeof(m_tcb_t)`.
- **The scheduler wraps at `task_count`, not `M_MAX_TASKS`**, so unused slots never run.
- **A fixed maximum, not a heap.** Static allocation only. Letting the caller supply the
  stack, as in FreeRTOS's `xTaskCreateStatic`, is still an option.

## Calling C from PendSV

- `bl` overwrites `LR`, which holds EXC_RETURN, so `LR` is pushed first, together with `r4`
  to keep the stack 8-byte aligned. Handlers run on MSP, so this doesn't touch the task's
  stack.
- Nothing else is saved. The old SP is already in its TCB, and `r1` and `r2` are loaded again
  after the call. They have to be: `select_next_task` changes `current_tcb`.

## Verified on hardware (2026-12-27)

- **Task order**, stopping at `select_next_task` and printing `current_tcb - tcbs`: 0, 1, 0
  with two tasks, and 0, 1, 2, 0 with three tasks and `M_MAX_TASKS` at 4. The empty slot was
  never chosen.
- **`R4-R11`**, with the GDB register test from the Phase 2 design review, after 2a and again
  after 2b. Both tasks got their own values back over two rounds. `PendSV_Handler` hasn't
  changed since.
- Image with three tasks: 5300 text / 104 data / 3448 bss.

**Checked by building only:** `M_MAX_TASKS` at 1 and 28 links, and 40 fails with
`region RAM overflowed`.

## Mistakes worth remembering

- **Checking for the end before adding** let the index reach `task_count`. `tcbs[2]` was
  `task_count` itself, so PendSV would have used 2 as a stack pointer. Add first, then wrap.
- **`current_tcb` declared as `uint32_t *`.** `+ 1` would always move 4 bytes, the same trap as
  `lsl #2`. The compiler rejected it.
- **Leaving `lsl #2` in after switching to a pointer.** It assembles, and computes an address
  with no memory behind it.
- **One `ldr r0, [r0]` too few in `SVC_Handler`.** It takes three loads: the address of
  `current_tcb`, the TCB, the saved SP. With two, the TCB is used as the stack.
- **`ldr r0, =tcbs` in `SVC_Handler`** worked only because the first task is `tcbs[0]`.
- **A missing `\n` in inline asm** joins two instructions. The assembler reports "junk at end
  of line".

## Expected with three tasks

LD2 should change every 1.5 s, not every 1 s. `blink`'s 1000-tick wait ends during another
task's turn, and it can't act until its own turn comes round at 1500. Phase 4's blocking delay
fixes this.
