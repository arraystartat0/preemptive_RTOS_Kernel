#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "m_kernel_config.h"

#define M_MS_PER_SECOND 1000U // Number of milliseconds in one second

/* Convert milliseconds to ticks
 * Largest value of ms that can be converted to ticks without overflow is 4294966 at 1000Hz, ~71m.
 */
#define M_MS_TO_TICKS(ms) ((((ms) * M_TICK_RATE_HZ) + (M_MS_PER_SECOND - 1)) / M_MS_PER_SECOND) // Convert milliseconds to ticks
#define M_TICKS_TO_MS(ticks) (((ticks) * M_MS_PER_SECOND) / M_TICK_RATE_HZ) // Convert ticks to milliseconds

#define M_WAIT_FOREVER UINT32_MAX

// turns the kernel on and starts the timer.
void m_kernel_start(void);
// ticks since startup 
uint32_t m_kernel_get_tick_count(void);
// returns true if the kernel is running, false otherwise. This can be used to check if the kernel has been started and is currently active.
bool m_kernel_is_running(void);

// the lower the priority number, the higher priority, UINT32_MAX is reserved for idle and passing it traps.
void m_task_create(uint32_t priority, void (*task_function)(void));
void m_task_yield(void); // voluntarily yield the CPU to allow other tasks to run
void m_task_delay(uint32_t ticks); // delay the current task for a specified number of ticks, allowing other tasks to run during this period.

__attribute__((warn_unused_result)) uint32_t m_enter_critical_section(void); // Enter a critical section, disabling interrupts and returning the previous interrupt state
void m_exit_critical_section(uint32_t prev_state); // Exit a critical section, restoring the previous interrupt state

// only m_sem_* functions may touch this field. 
typedef struct {
    uint32_t count;
} m_sem_t;

void m_sem_create(m_sem_t *sem, uint32_t count);
bool m_sem_take(m_sem_t *sem, uint32_t timeout_ticks);
void m_sem_give(m_sem_t *sem);

typedef struct {
    void *owner;
} m_mutex_t;

void m_mutex_create(m_mutex_t *mutex);
bool m_mutex_lock(m_mutex_t *mutex, uint32_t timeout_ticks);
void m_mutex_unlock(m_mutex_t *mutex);