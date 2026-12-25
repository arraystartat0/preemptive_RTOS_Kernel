#include "m_kernel.h"
#include "m_port.h"
#include "stm32f3xx.h" // dispatcher
// reload value for SysTick timer
#define SYSTICK_RELOAD_VALUE ((M_CORE_CLOCK_HZ / M_TICK_RATE_HZ) - 1)

_Static_assert(SYSTICK_RELOAD_VALUE <= 0xFFFFFF, "SysTick reload value exceeds 24 bits");
_Static_assert(SYSTICK_RELOAD_VALUE != 0, "SysTick reload value must be greater than zero");
_Static_assert(M_CORE_CLOCK_HZ % M_TICK_RATE_HZ == 0, "M_CORE_CLOCK_HZ must be divisible by M_TICK_RATE_HZ for proper SysTick operation");

static volatile uint32_t tick_count = 0;
static bool kernel_running = false;

void m_kernel_start(void) {
    // Set the reload value for the SysTick timer
    SysTick->LOAD = SYSTICK_RELOAD_VALUE;
    // Reset the current value of the SysTick timer
    SysTick->VAL = 0;
    // NVIC priority for SysTick interrupt
    NVIC_SetPriority(SysTick_IRQn, (1UL << __NVIC_PRIO_BITS) - 1); // Set to lowest priority
    // Enable SysTick timer, its interrupt, and select processor clock (HCLK)
    SysTick->CTRL = SysTick_CTRL_ENABLE_Msk | SysTick_CTRL_TICKINT_Msk | SysTick_CTRL_CLKSOURCE_Msk;
    kernel_running = true; // Mark the kernel as running
}

void SysTick_Handler(void) {
    tick_count++; // Increment the global tick count on each SysTick interrupt
}

uint32_t m_kernel_get_tick_count(void) {
    return tick_count;
}

bool m_kernel_is_running(void) {
    return kernel_running;
}
