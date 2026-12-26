#include "delay.h"
#include "m_kernel.h" // for tick count and kernel functions
#include "stm32f3xx.h" // dispatcher

void delay_ticks(uint32_t ticks) {
    if (!m_kernel_is_running() || __get_IPSR() != 0) {
        // If the kernel is not running, we cannot perform a delay
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    if (ticks == 0) {
        return; // No delay needed for zero ticks
    } 
    uint32_t start_tick = m_kernel_get_tick_count(); // Get the current value of the timer since kernel started
    uint32_t elapsed_ticks = 0; // Initialize elapsed ticks to zero

    while (elapsed_ticks < (ticks + 1)) {
        uint32_t current_tick = m_kernel_get_tick_count(); // Get the current value of the SysTick timer
        elapsed_ticks = current_tick - start_tick; // Calculate the number of ticks that have elapsed

    }
}