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
| 5 | Fair turns: each task has its own 500-tick turn and a place in line, replacing one shared countdown |
| 6 | The length of a turn became a setting, `M_TIME_SLICE_TICKS`, and went from 500 ticks to 10 |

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
- **Equal tasks queue.** Each has its own turn of `M_TIME_SLICE_TICKS`, and only the running task's turn counts
  down. When it is used up, or the task yields or blocks, the task joins the back of the line. A
  preempted task keeps the rest of its turn and resumes.
- **Place in line is a ticket number.** `next_queue_position` goes up by one and the task takes a
  copy. The task with the biggest `next_queue_position - queue_position` has waited longest. The
  subtraction is safe when the counter wraps.
- **Only `select_next_task` hands out tickets.** It runs in PendSV, where nothing can interrupt it.
  `m_task_yield` just sets the ticks left to 0.
- **Waking preempts only for a strictly lower number.** Equal tasks switch when a turn ends.
- **A turn is 10 ticks by default.** 500 was chosen in Phase 2 so that switches could be seen on
  the LED. At 500, each of three busy equal tasks waited a full second for its next turn. The cost
  of a shorter turn is more switching, which Phase 8 will measure.
- **Launch uses the same search.** `m_kernel_start` calls `select_next_task()`, so the best task
  starts first and equal ones start in creation order.
  Changing `current_tcb` outside PendSV is safe there: no task has run, so there is nothing to
  save, and SysTick is still off.

## Compared with FreeRTOS

The scheduling rules are close to the same. The implementation is simpler:

| | This kernel | FreeRTOS |
|---|---|---|
| Priority numbers | Lower is more important | Higher is more important |
| Finding the next task | Checks every task | A READY list for each priority |
| Waking sleepers | Checks every task, every tick | A list sorted by wake time |
| Time slice | A setting, 10 ticks here | 1 tick by default |
| Turns among equals | A preempted task keeps the rest of its turn | Each list remembers whose turn is next. An interruption can end a turn early |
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
| Sleep times in the demo | RAM read over SWD while running | `blink` slept at 1001 and 2002, the others at multiples of 101, idle in between |
| Fair turns | `blink` 0, looping on `m_task_delay(499)`; `count` and `countC` 1, never sleeping | Before stage 5: no `C` at all. After: blocks of 5754 to 5756 letters each, over 15 full blocks |
| Demo after stage 5 | Serial, 32 seconds | 20 `BC` pairs per `A`, sometimes 19, as before |

All of these were run with 500-tick turns. Everything above "Fair turns" was run before stage 5. Preemption, the 4-`C`s case and launch order
were repeated after it only in simulation, described below.

**10-tick turns have been checked only in simulation and by building**, not on the board.

Final image: 5876 text / 100 data / 4088 bss.

**Not recorded:** the serial output of the preemption test, so nothing on file shows that
`countC`, the least important task, never ran.

**Not rerun:** the `R4-R11` register test. `PendSV_Handler` didn't change in this phase.

**Checked by building only:** `M_MAX_TASKS` at 26 links with the demo, and 27 fails with
`region RAM overflowed`.

## The equal-task starvation bug

Stage 4 had one shared 500-tick countdown, and the search continued from the task that ran last,
even if that was a more important one. Whenever a high-priority task went back to sleep, its
equals started again from the slot after it. With a priority 0 task looping on
`m_task_delay(499)`, it woke on the same tick as every countdown and took the switch meant for the
other equal task. One got 100% of the CPU and the other 0%. The board showed the same.

**The first idea wasn't enough.** Giving ties to the task picked longest ago guarantees everyone a
turn, but not a useful one: in a model, one timing left a task with about one tick in every 500.
Keeping the rest of an interrupted turn fixed that.

**How the fix was tested off the board.** The C functions from `m_port.c` were compiled on the PC with
the registers stubbed out, and driven by simulated ticks:

| Case | Result |
|---|---|
| `m_task_delay(499)` | 50% / 50% |
| 300 random timings | The smaller share was never below 49.1% |
| Three busy equal tasks | A third each |
| Counter wrapping past `UINT32_MAX` | 50% / 50% |
| Preemption, 4 `C`s per `A`, launch order | The same as on the board before the fix |

The same cases were run again with 10-tick turns:

| Case | Result |
|---|---|
| `m_task_delay(499)` | 50% / 50%, and all 9,999 turns were exactly 10 ticks |
| 300 random timings | The smaller share was 50.0% |
| Equal priorities, one never sleeping | 18 or 19 `C`s per `A` instead of 4, because `countC` now waits at most 10 ticks for its turn |
| Demo, preemption, launch order | Unchanged |

`M_TIME_SLICE_TICKS` at 0, or missing, fails the build.

---

## Known limits

- **A task that never sleeps or yields starves everything less important.** That is how fixed
  priorities work, not a bug.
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
- **Raising the task's own `queue_position` instead of the shared counter.** The counter stayed at
  0, so the subtraction wrapped and the task that had just run looked like the longest waiting.
- **Counting down every READY task's turn.** Only the running task is using its turn up.
- **Subtracting from a turn that is already 0.** A tick can land between `m_task_yield` clearing it
  and PendSV. 0 minus 1 would give a turn of about 4 billion ticks.
- **Deleting the 500-tick countdown**, twice. Waking and time slicing are separate reasons to
  switch, and both are needed. The second time, `-Werror` caught the unused variable.
- **Testing priorities with tasks that all sleep.** The output is the same as with equal
  priorities, because nobody is competing for the CPU. One task has to stay busy.
