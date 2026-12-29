# Phase 4 notes

How yielding, blocking delays, the idle task and priorities were built, how each stage was
checked, and the mistakes made along the way. This is a record: where it disagrees with
[CLAUDE.md](../CLAUDE.md), CLAUDE.md is current.

---

## What was built

| Stage | Change |
|---|---|
| 1 | `m_task_yield()`: a task asks for a switch by pending PendSV |
| 2 | READY and BLOCKED states, and an idle task that runs when nothing is READY |
| 3 | `m_task_delay()`: a task blocks, and SysTick wakes it. `delay.c` and `delay.h` were deleted |
| 4 | Fixed priorities: the most important READY task runs, and waking one preempts at once |

## Decisions

- **Two separate questions.** *Switch now?* is answered by whoever pends PendSV. *Who next?*
  is answered only by `select_next_task`.
- **Only two states.** RUNNING would repeat what `current_tcb` already says. SUSPENDED was
  left out because nothing needs it.
- **Idle has its own slot, `tcbs[M_MAX_TASKS]`**, outside `task_count`. It never takes one of
  the user's slots and never joins the search.
- **A sleeping task stores its start tick and the ticks asked for**, and wakes when
  `now - start > ticks`. The subtraction is safe when the tick count wraps. Using `>` gives
  *at least* the ticks asked for, so 1000 becomes 1001.
- **A lower number is more important.** Idle has `UINT32_MAX`, so `m_task_create` traps on it.
- **The search starts after the current task and ends on it**, and a later task wins only with
  a strictly lower number. That is what makes equal tasks take turns.
- **Waking preempts only for a strictly lower number.** Equal tasks switch when the 500-tick
  countdown fires, or when the running one yields or blocks.
- **Launch uses the same search.** `m_kernel_start` points `current_tcb` at idle and calls
  `select_next_task()`, so the best task starts first and equal ones start in creation order.
  Changing `current_tcb` outside PendSV is safe there: no task has run, so there is nothing to
  save, and SysTick is still off.

## Compared with FreeRTOS

The scheduling rules are close to the same. The implementation is simpler:

| | This kernel | FreeRTOS |
|---|---|---|
| Priority numbers | Lower is more important | Higher is more important |
| Finding the next task | Checks every task | A READY list for each priority |
| Waking sleepers | Checks every task, every tick | A list sorted by wake time |
| Time slice | 500 ticks | 1 tick by default |
| Turns among equals | Restart after whichever task ran last | Each list remembers whose turn is next |
| Delay of `n` ticks | At least `n` | Can be up to one tick short |

## Verified on hardware (2026-12-27 and 2026-12-28)

`compare-sections` matched before each GDB check.

| What | How | Result |
|---|---|---|
| Yield | Three tasks, each sending a letter and yielding | `ABCABC...`. One letter was skipped about every 5,755, which matches the forced switch every 500 ms |
| Skipping a BLOCKED task | Set `state` from GDB | With B blocked, `ACACAC` |
| Idle | All three set to BLOCKED from GDB | Halted in `m_idle_task`, slot 4. Setting A to READY brought it back |
| Blocking delay | Break on `gpio_write_pin` | Ticks 0, 1001, 2002 |
| Equal priorities, all sleeping | Demo, all at 1 | 20 `BC` pairs per `A`, sometimes 19. The same as before priorities |
| Preemption | `blink` 0; `count` 1, never sleeping; `countC` 2 | `blink` ran at ticks 0, 1001 and 2002 while `count` was busy. Waiting for the countdown would have given 1500 |
| Equal priorities, one never sleeping | As above, but `countC` 1 | One `B`, then exactly 4 `C`s per `A` for over two minutes |
| Launch order | `countC` 0, the others 1; break on all three | `countC`, `blink`, `count` |
| Reserved priority | `UINT32_MAX` | `SIGTRAP` in `m_task_create`, called from `main` |
| Final demo | RAM read over SWD while running | `blink` slept at 1001 and 2002, the others at multiples of 101, idle in between |

Final image: 5768 text / 104 data / 4040 bss.

**Not recorded:** the serial output of the preemption test, so nothing on file shows that
`countC`, the least important task, never ran.

**Not rerun:** the `R4-R11` register test. `PendSV_Handler` didn't change in this phase.

**Checked by building only:** `M_MAX_TASKS` up to 27 links with the demo, and 28 fails with
`region RAM overflowed`.

## Known limits

- **Equal tasks can share unevenly, and one can be starved.** The search continues from the
  task that ran last, even if that was a more important one. Each time a high-priority task
  goes back to sleep, its equals start again from the slot after it.

  A tick-level model of the scheduler shows how far this goes. It reproduces the demo and the
  4-`C`s result above, but these figures haven't been measured on the board. One priority 0
  task calls `m_task_delay(n)` in a loop while two priority 1 tasks never sleep:

  | `n` | CPU shared between the two equal tasks |
  |---|---|
  | 299 | 80% / 20% |
  | 499 | **100% / 0%** |
  | 999 | 50% / 50% |

  At 499 the high-priority task wakes on the same tick as every countdown. It takes the
  switch that should have moved to the other equal task.
- **A task can get a short first turn.** The countdown isn't reset on a switch, so a task that
  has just been switched in gets whatever is left of the 500 ticks.
- **`m_task_delay(UINT32_MAX)` never wakes**, because `now - start` can't exceed it.
- **The write order in `m_task_delay` isn't guaranteed.** The two time fields must be written
  before `state`, or a tick in between could wake the task using old values. They aren't
  `volatile`, so the compiler may reorder them. GCC 15.2 keeps the order at `-O0` and `-O2`.

## Mistakes worth remembering

- **Copying `svc 0` into `m_task_yield`.** SVC launches a task without saving the current one.
  A yield has to pend PendSV.
- **Leaving out `DSB` and `ISB` after pending PendSV.** The task can run a few more
  instructions first, which matters once it has marked itself BLOCKED.
- **Recursion in `select_next_task`** to skip a blocked task. Each call used 8 bytes of the main
  stack, and with nothing READY it would never have ended.
- **`break` instead of `return` in the first search loop.** It fell through to the line that
  picks idle.
- **Comparing a priority with `saved_sp`.** `best_task` has to be a TCB pointer: remember which
  task is best, not one value from inside it.
- **Keeping the early `return` once priorities existed.** It stops at the first READY task, and
  a later one may be more important.
- **`READY && no best || lower number`.** Without brackets round the second half, a BLOCKED
  task with a low number wins.
- **Checking `current_tcb` instead of `tcbs[i]`** in SysTick's wake-up loop.
- **Deleting the 500-tick countdown**, twice. Waking and time slicing are separate reasons to
  switch, and both are needed. The second time, `-Werror` caught the unused variable.
- **Testing priorities with tasks that all sleep.** The output is the same as with equal
  priorities, because nobody is competing for the CPU. One task has to stay busy.
