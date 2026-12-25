#include <stddef.h>
#include "m_kernel.h"
#include "m_port.h"
#include "stm32f3xx.h" // dispatcher
// reload value for SysTick timer
#define SYSTICK_RELOAD_VALUE ((M_CORE_CLOCK_HZ / M_TICK_RATE_HZ) - 1)
#define SWITCH_PERIOD_TICKS 500U
// stack size constant
#define STACK_SIZE 512U // Stack size in bytes for each task
#define NUM_TASKS 2U // Maximum number of tasks supported by the kernel
#define TASK_STACK_SIZE (STACK_SIZE / sizeof(uint32_t)) // Stack size in words for each task

_Static_assert(STACK_SIZE % 8 == 0, "STACK_SIZE must be a multiple of 8 bytes for proper stack alignment");

static uint32_t task_stacks[NUM_TASKS][TASK_STACK_SIZE] __attribute__((aligned(8))); // Stack memory for each task

__attribute__((used)) static uint32_t *task_stack_pointers[NUM_TASKS]; // Pointer to the top of the stack for the tasks

_Static_assert(STACK_SIZE > 64, "STACK_SIZE must be greater than 64 bytes");
_Static_assert(NUM_TASKS > 0, "NUM_TASKS must be greater than zero");

static uint32_t task_count = 0; // Number of tasks currently created

static void m_trap_function(void) {
    // This function is called when a task returns, which should never happen.
    // Trigger a breakpoint for debugging purposes
    __BKPT(0);
    while(1) {
        // Infinite loop to halt execution
    }
}

void m_task_create(void (*task_function)(void)) {
    if (task_function == NULL || task_count >= NUM_TASKS || m_kernel_is_running()) {
        // Invalid task function or maximum number of tasks reached or kernel is already running
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }

    // Initialize the stack for the new task
    uint32_t *saved_sp = &task_stacks[task_count][TASK_STACK_SIZE - 16]; // Point to the bottom of the stack frame
    saved_sp[0] = 0x04040404; // r4
    saved_sp[1] = 0x05050505; // r5
    saved_sp[2] = 0x06060606; // r6
    saved_sp[3] = 0x07070707; // r7
    saved_sp[4] = 0x08080808; // r8
    saved_sp[5] = 0x09090909; // r9
    saved_sp[6] = 0x10101010; // r10
    saved_sp[7] = 0x11111111; // r11
    saved_sp[8] = 0x00000000; // r0
    saved_sp[9] = 0x01010101; // r1
    saved_sp[10] = 0x02020202; // r2
    saved_sp[11] = 0x03030303; // r3
    saved_sp[12] = 0x12121212; // r12
    saved_sp[13] = (uint32_t)m_trap_function; // lr (link register) set to the trap function
    saved_sp[14] = ((uint32_t) task_function) & ~1U; // pc (program counter) set to the task function
    saved_sp[15] = 0x01000000; // xPSR (Thumb state bit set)
    task_stack_pointers[task_count] = saved_sp; // Store the stack pointer for the new task
    task_count++; // Increment the task count
}

__attribute__((naked)) void SVC_Handler(void) {
    __asm volatile (
        "ldr r0, =task_stack_pointers\n" // Load the address of task_stack_pointers into r0
        "ldr r0, [r0]\n" // Load the current task's stack pointer into r0
        "ldmia r0!, {r4-r11}\n" // Restore r4-r11 from the stack
        "msr psp, r0\n" // Update the Process Stack Pointer (PSP) with the restored stack pointer
        "ldr lr, =0xFFFFFFFD\n" // Set the Link Register (LR) to indicate return to Thread mode using PSP
        "ldr r1, =0xE000E010\n" // Load the address of SysTick's control register (SysTick->CTRL)
        "ldr r2, =0x00000007\n" // ENABLE (bit 0) | TICKINT (bit 1) | CLKSOURCE = HCLK (bit 2)
        "str r2, [r1]\n" // Start the tick here: nothing at SysTick's priority can run until this handler returns into the first task
        "bx lr\n" // Branch to the address in LR (return from exception)
    );
}

__attribute__((used)) static uint32_t current_task_index = 0; // Index of the currently running task

__attribute__((naked)) void PendSV_Handler(void) {
    __asm volatile (
        "mrs r0, psp\n" // Move the current Process Stack Pointer (PSP) to r0
        "stmdb r0!, {r4-r11}\n" // Store r4-r11 onto the stack (save context)
        "ldr r1, =current_task_index\n" // Load the address of current_task_index into r1
        "ldr r2, [r1]\n" // Load the current task index into
        "ldr r3, =task_stack_pointers\n" // Load the address of task_stack_pointers into r3
        "str r0, [r3, r2, lsl #2]\n" // Store the current stack pointer for the current task
        "eor r2, r2, #1\n" // Toggle the task index (0 -> 1 or 1 -> 0)
        "str r2, [r1]\n" // Update current_task_index with the new task index
        "ldr r0, [r3, r2, lsl #2]\n" // Load the stack pointer for the next task
        "ldmia r0!, {r4-r11}\n" // Restore r4-r11 from the stack (restore context)
        "msr psp, r0\n" // Update the Process Stack Pointer (PSP) with the restored stack pointer
        "bx lr\n" // Branch to the address in LR (return from exception)
    );
}

_Static_assert(NUM_TASKS == 2, "NUM_TASKS must be equal to 2 for this implementation");

_Static_assert(SYSTICK_RELOAD_VALUE <= 0xFFFFFF, "SysTick reload value exceeds 24 bits");
_Static_assert(SYSTICK_RELOAD_VALUE != 0, "SysTick reload value must be greater than zero");
_Static_assert(M_CORE_CLOCK_HZ % M_TICK_RATE_HZ == 0, "M_CORE_CLOCK_HZ must be divisible by M_TICK_RATE_HZ for proper SysTick operation");

static volatile uint32_t tick_count = 0;
static uint32_t switch_count_down = SWITCH_PERIOD_TICKS; // Counter to track the number of ticks for task switching
static bool kernel_running = false;

void m_kernel_start(void) {
    if (task_count != NUM_TASKS) {
        // Not all tasks have been created, cannot start the kernel
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    // Set the reload value for the SysTick timer
    SysTick->LOAD = SYSTICK_RELOAD_VALUE;
    // Reset the current value of the SysTick timer
    SysTick->VAL = 0;
    // NVIC priority for SysTick interrupt
    NVIC_SetPriority(SysTick_IRQn, (1UL << __NVIC_PRIO_BITS) - 1); // Set to lowest priority
    // Set PendSV to lowest priority for context switching
    NVIC_SetPriority(PendSV_IRQn, (1UL << __NVIC_PRIO_BITS) - 1);
    kernel_running = true; // Mark the kernel as running
    __asm volatile ("ldr r0, =0xE000ED08\n"
                   "ldr r0, [r0]\n"
                   "ldr r0, [r0]\n" // todo: understand what this does.
                   "msr msp, r0\n" // Set Main Stack Pointer (MSP) to the initial stack pointer
                   "svc 0\n"
                   ); // Trigger SVC to start the first task
    m_trap_function(); // Should never reach here; if it does, trap
}

void SysTick_Handler(void) {
    tick_count++; // Increment the global tick count on each SysTick interrupt
    switch_count_down--; // Decrement the task switch counter
    if (switch_count_down == 0) {
        switch_count_down = SWITCH_PERIOD_TICKS; // Reset the counter for the next switch
        SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; // Trigger PendSV for context switching
    }
}

uint32_t m_kernel_get_tick_count(void) {
    return tick_count;
}

bool m_kernel_is_running(void) {
    return kernel_running;
}
