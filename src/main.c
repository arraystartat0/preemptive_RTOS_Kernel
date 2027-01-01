#include "stm32f3xx.h" // dispatcher
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "uart.h"
#include "m_kernel.h"
#include "gpio.h"
#include "clock.h"

// golden variables to populate the .data and .bss sections
volatile uint32_t golden_data = 0xDEADBEEF; // This variable is initialized and should be in .data
volatile uint32_t golden_bss = 0; // explicitely initialized to zero, should be in .bss

// .data section boundary symbols defined by the linker script
extern uint32_t _sidata; // start address for the initialization values of the .data section
extern uint32_t _sdata;  // start address for the .data section
extern uint32_t _edata;  // end address for the .data section

// Standard GCC linker symbols for the .bss section boundary
extern uint8_t _sbss; // Start of .bss in RAM
extern uint8_t _ebss; // End of .bss in RAM

static m_mutex_t test;

static bool is_data_properly_initialized(void) {
    // Test 1: Fail if .data range is zero or inverted
    if (&_sdata >= &_edata) {
        return false; 
    }

    // Test 2: Axiom check (an axiom check is a logical assertion about the expected state)
    if (golden_data != 0xDEADBEEF) {
        return false; // Fail: The golden_data variable was not properly initialized
    }
    return true; // Success: The golden_data variable is properly initialized
}

static bool is_bss_properly_zeroed(void) {
    if(golden_bss != 0) return false; // Fail: The golden_bss variable was not properly zeroed (non circular)

    // catches partial zero
    uint8_t *bss_ptr = &_sbss;  
    while (bss_ptr < &_ebss) {
        if (*bss_ptr++ != 0) {
            return false; // Fail: Found a non-zero byte in the .bss section
        }
    }

    return true; // Success: The entire .bss section is clean and zeroed
}

#if 0 // the three-task demo, off while testing priority inversion
static void blink(void) {
    for (;;){
        gpio_write_pin(GPIOA, 5, GPIO_HIGH); // Set PA5 high
        m_task_delay(M_MS_TO_TICKS(1000)); // Delay for 1000 milliseconds
        gpio_write_pin(GPIOA, 5, GPIO_LOW); // Set PA5 low
        m_task_delay(M_MS_TO_TICKS(1000)); // Delay for 1000 milliseconds
        uart2_putc('A'); // Send 'A' over UART
    }
}

static void count(void) {
    volatile int counter = 0;
    for(;;) {
        counter++; // Increment the counter
        uart2_putc('B'); // Send 'B' over UART2
        m_task_delay(M_MS_TO_TICKS(100)); // Delay for 100 milliseconds
    }
}

static void countC(void) {
    volatile int counter = 0;
    for(;;) {
        counter++; // Increment the counter
        uart2_putc('C'); // Send 'C' over UART2
        m_task_delay(M_MS_TO_TICKS(100)); // Delay for 100 milliseconds
    }
}
#endif

// Priority inversion demo. Low holds the mutex while it works, then sleeps for good.
static void low(void) {
    volatile uint32_t counter = 0;
    if(m_mutex_lock(&test, M_MS_TO_TICKS(200))){
        for (uint32_t i = 0; i < 100000; i++){
            counter++;
        }
        m_mutex_unlock(&test);
    }
    for (;;){
        m_task_delay(M_MS_TO_TICKS(1000)); // a task must never return
    }
}

static void medium(void){
    m_task_delay(M_MS_TO_TICKS(10));
    uint32_t tick_count = m_kernel_get_tick_count();
    while(m_kernel_get_tick_count() - tick_count < M_MS_TO_TICKS(500)){
        // do nothing
    }
    for (;;){
        m_task_delay(M_MS_TO_TICKS(1000)); // a task must never return
    }
}

volatile uint32_t high_wait_ticks = 0;

static void high(void){
    m_task_delay(M_MS_TO_TICKS(5));
    uint32_t tick_count = m_kernel_get_tick_count();
    if(m_mutex_lock(&test, M_WAIT_FOREVER)){
        high_wait_ticks = m_kernel_get_tick_count() - tick_count;
        m_mutex_unlock(&test);
    }
    for (;;){
        m_task_delay(M_MS_TO_TICKS(1000)); // a task must never return
    }
}

int main(void){
    // Verify that the startup code correctly cleared RAM for .bss
    if (!is_bss_properly_zeroed()) {
        while(1); 
    }

    if(!is_data_properly_initialized()) {
        while(1); 
    }

    clock_init();

    // never set after uart init, the GPIOA clock needs to be enabled before initializing the UART2 peripheral, which uses GPIOA pins for TX and RX.
    gpio_init_output(GPIOA, 5); // Initialize PA5 as output
    
    uart2_init();
    // todo: understand what this does: and why we couldn't just use printf earlier.
    setvbuf(stdout, NULL, _IONBF, 0);   
    m_mutex_create(&test);
    // m_task_create(1U, blink);
    // m_task_create(1U, count);
    // m_task_create(1U, countC);
    m_task_create(3U, low);
    m_task_create(2U, medium);
    m_task_create(1U, high);
    printf("Booting RTOS Kernel\r\n");  
    printf("Made by Maneet Bhatt\r\n");  
    m_kernel_start();
}
