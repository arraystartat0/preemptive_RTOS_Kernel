# Measurements to take

Everything waiting for an oscilloscope and logic analyzer, to be done in one session on or after
2027-01-07. This is most of Phase 6. Add a row when a step produces something worth measuring, and fill in the result then.

## Rules for every measurement

- **Tag the commit when the code is ready to measure.** Some rows need old behaviour: the "before"
  row for priority inversion needs the mutex as it was before inheritance.
- Record the tag, the optimization level (`-O0` or `-O2`) and the probe setup with each result.
- Write down what you expect *before* measuring. A surprise is only visible against a prediction.
- Toggling a pin takes time too. Measure two toggles in a row first, and subtract that.
- Give each task its own pin, high while it has work to do. Check the free pins in UM1724.
- `gpio_init_output` sets the slowest output speed. See the `OSPEEDR` todo in `gpio.c` before
  trusting an edge.

## To measure

| # | Phase | What | How | Tool | Tag | Expected | Result |
|---|---|---|---|---|---|---|---|
| 1 | 4 | A busy, more important task starves a less important one | One pin per task | Logic analyzer | | | |
| 2 | 4 | Equal tasks take turns of `M_TIME_SLICE_TICKS` | Two busy tasks, one pin each | Logic analyzer | | | |
| 3 | 5 | Longest time interrupts stay masked, as a fixed part plus a cost per task | Pin high while `select_next_task` is masked. Repeat with 4 and 20 tasks | Oscilloscope | | | |
| 4 | 5 | Giving a semaphore from an ISR until the waiting task runs | Pin high in the ISR, low in the task | Oscilloscope | | | |
| 5 | 5 | Priority inversion **before** inheritance: how long High waits | One pin each for Low, Medium, High and "mutex held" | Logic analyzer | `priority-inversion` | 527 ms with Medium busy for 500 ms, 27 ms without Medium | |
| 6 | 5 | The same **after** inheritance | Same setup and same Medium workload as row 5 | Logic analyzer | | | |
| 7 | 5 | A timeout wakes the task on time | Pin high while waiting, on a semaphore nobody gives | Logic analyzer | | | |
| 8 | 6 | Context switch time | `DWT->CYCCNT`, confirmed with a pin | Oscilloscope | | | |
| 9 | 6 | Worst-case interrupt latency | Trigger an interrupt while the kernel is busy | Oscilloscope | | | |
| 10 | 6 | Cost of one tick, with every task slot used | Pin high inside `SysTick_Handler` | Oscilloscope | | | |

Take rows 8 to 10 at `-O2`, with the stack overflow check already in, since it runs at every switch.
Row 8 also gives the cost of a turn: switch time / turn length, for the default of 10 ticks.

For rows 5 and 6, repeat with Medium running for two different lengths. Before inheritance High's
wait should grow with Medium's run. After it, the wait should stay the same.

## Checked without a scope

Results from GDB, tick counts or `DWT->CYCCNT` go here, so the scope can confirm them later.

| Date | Row | Method | Result |
|---|---|---|---|
| 2027-01-01 | 5 | Tick count before and after High's `m_mutex_lock`, read in GDB. `-O0`, 1 ms tick | **527 ms** with Medium busy for 500 ms, **27 ms** without Medium. The difference is exactly Medium's run |
