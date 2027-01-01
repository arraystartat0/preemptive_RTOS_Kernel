#include <stddef.h>
#include "m_kernel.h"
#include "m_port.h"
#include "stm32f3xx.h" // dispatcher
// reload value for SysTick timer
#define SYSTICK_RELOAD_VALUE ((M_CORE_CLOCK_HZ / M_TICK_RATE_HZ) - 1)
// stack size constant
#define STACK_SIZE 512U // Stack size in bytes for each task
#define TASK_STACK_SIZE (STACK_SIZE / sizeof(uint32_t)) // Stack size in words for each task

#define IDLE_PRIORITY UINT32_MAX

typedef struct {
    uint32_t *saved_sp;
    uint32_t sleep_time;
    uint32_t num_of_ticks_asked;
    uint32_t priority; // smaller = higher
    uint32_t ticks_left_in_turn;
    uint32_t queue_position;
    void     *addr_of_waiting;
    enum {
        TIMED_OUT,
        OBTAINED
    } wake_reason;
    enum {
        TASK_READY,
        TASK_BLOCKED
    } state;
} m_tcb_t;

_Static_assert(STACK_SIZE % 8 == 0, "STACK_SIZE must be a multiple of 8 bytes for proper stack alignment");

static uint32_t task_stacks[M_MAX_TASKS + 1][TASK_STACK_SIZE] __attribute__((aligned(8))); // Stack memory for each task

__attribute__((used)) static m_tcb_t tcbs[M_MAX_TASKS + 1]; // Task control blocks, one per task

_Static_assert(offsetof(m_tcb_t, saved_sp) == 0, "saved sp must be at offset 0 for asm context switch.");
_Static_assert(STACK_SIZE > 64, "STACK_SIZE must be greater than 64 bytes");
_Static_assert(M_MAX_TASKS > 0, "M_MAX_TASKS must be greater than zero");
_Static_assert(M_TIME_SLICE_TICKS > 0, "M_TIME_SLICE_TICKS must be greater than zero");

static uint32_t task_count = 0; // Number of tasks currently created

__attribute__((used)) static m_tcb_t *current_tcb = &tcbs[0]; // Pointer to the currently running task's TCB

static void m_trap_function(void) {
    // This function is called when a task returns, which should never happen.
    // Trigger a breakpoint for debugging purposes
    __BKPT(0);
    while(1) {
        // Infinite loop to halt execution
    }
}

static void setup_task_stack(uint32_t slot_num, uint32_t priority, void(*task_function) (void)){
    uint32_t *saved_sp = &task_stacks[slot_num][TASK_STACK_SIZE - 16]; // Point to the bottom of the stack frame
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
    tcbs[slot_num].saved_sp = saved_sp; // Store the stack pointer for the new task
    tcbs[slot_num].state = TASK_READY;
    tcbs[slot_num].priority = priority;
    tcbs[slot_num].ticks_left_in_turn = M_TIME_SLICE_TICKS; // Initialize the time slice for the task
    tcbs[slot_num].queue_position = 0; // Initialize the queue position for round-robin scheduling
    tcbs[slot_num].wake_reason = TIMED_OUT;
    tcbs[slot_num].addr_of_waiting = NULL;
}

static void task_yield_work(void){
    current_tcb->ticks_left_in_turn = 0;
    SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; // Trigger PendSV for context switching
    __DSB(); // Data Synchronization Barrier to ensure all memory accesses are complete before switching tasks
    __ISB(); // Instruction Synchronization Barrier to ensure all instructions are completed before switching tasks
}

void m_task_create(uint32_t priority, void (*task_function)(void)) {
    if (task_function == NULL || task_count >= M_MAX_TASKS || m_kernel_is_running() || priority == IDLE_PRIORITY) {
        // Invalid task function or maximum number of tasks reached or kernel is already running
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }

    // Initialize the stack for the new task
    setup_task_stack(task_count, priority, task_function);
    task_count++; // Increment the task count
}

void m_task_yield(void) {
    if (!m_kernel_is_running() || __get_IPSR() != 0 || __get_PRIMASK()) {
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    task_yield_work();
}

__attribute__((naked)) void SVC_Handler(void) {
    __asm volatile (
        "ldr r0, =current_tcb\n" // Load the address of current_tcb into r0
        "ldr r0, [r0]\n" // Load the address of tcbs into r0
        "ldr r0, [r0]\n" // Load that task's saved stack pointer into r0 (saved_sp is at offset 0 of the TCB)
        "ldmia r0!, {r4-r11}\n" // Restore r4-r11 from the stack
        "msr psp, r0\n" // Update the Process Stack Pointer (PSP) with the restored stack pointer
        "ldr lr, =0xFFFFFFFD\n" // Set the Link Register (LR) to indicate return to Thread mode using PSP
        "ldr r1, =0xE000E010\n" // Load the address of SysTick's control register (SysTick->CTRL)
        "ldr r2, =0x00000007\n" // ENABLE (bit 0) | TICKINT (bit 1) | CLKSOURCE = HCLK (bit 2)
        "str r2, [r1]\n" // Start the tick here: nothing at SysTick's priority can run until this handler returns into the first task
        "bx lr\n" // Branch to the address in LR (return from exception)
    );
}

static uint32_t next_queue_position = 0; // Goes up by one each time a task joins the back of the line. A lower queue_position means a longer wait

__attribute__((used)) static void select_next_task(void) {
    uint32_t primask = m_enter_critical_section();
    m_tcb_t *best_task = NULL;
    if(current_tcb->ticks_left_in_turn == 0){
        next_queue_position++; // The next position at the back of the line
        current_tcb->queue_position = next_queue_position; // Update the queue position
        current_tcb->ticks_left_in_turn = M_TIME_SLICE_TICKS; // Reset the time slice for the current task
    }
    // Picks the most important READY task. Equal priorities take turns, and idle runs if nothing is READY
    for (uint32_t i = 0; i < task_count; i++){
        m_tcb_t *task = &tcbs[i];
        if (task->state != TASK_READY) {
            continue; // A sleeping task can't be picked
        }
        if (best_task == NULL || task->priority < best_task->priority) {
            best_task = task; // First READY task found, or a more important one
        } else if (task->priority == best_task->priority
                   && (next_queue_position - task->queue_position) > (next_queue_position - best_task->queue_position)) {
            best_task = task; // Equal priority, but this one has waited longer
        }
    }
    if (best_task != NULL) {
        current_tcb = best_task; // Switch to the highest priority ready task
    } else {
        current_tcb = &tcbs[M_MAX_TASKS]; // No ready tasks, switch to idle task
    }
    m_exit_critical_section(primask);
}


__attribute__((naked)) void PendSV_Handler(void) {
    __asm volatile (
        "mrs r0, psp\n" // Move the current Process Stack Pointer (PSP) to r0
        "stmdb r0!, {r4-r11}\n" // Store r4-r11 onto the stack (save context)
        "ldr r1, =current_tcb\n" // Load the address of current_tcb into r1
        "ldr r2, [r1]\n" // Load the address of the running task's TCB into r2
        "str r0, [r2]\n" // Save the task's stack pointer in its TCB (saved_sp is at offset 0)
        "push {r4, lr}\n" // Save EXC_RETURN (in lr) on the main stack, because bl overwrites lr. r4 only keeps the stack 8-byte aligned
        "bl select_next_task\n" // Let C update current_tcb. It may also overwrite r0-r3 and r12
        "pop {r4, lr}\n" // Get EXC_RETURN back for the bx lr at the end
        "ldr r1, =current_tcb\n" // Load the address again, since the call may have changed r1
        "ldr r2, [r1]\n" // Load the address of the next task's TCB, chosen by select_next_task
        "ldr r0, [r2]\n" // Load the next task's saved stack pointer from its TCB
        "ldmia r0!, {r4-r11}\n" // Restore r4-r11 from the stack (restore context)
        "msr psp, r0\n" // Update the Process Stack Pointer (PSP) with the restored stack pointer
        "bx lr\n" // Branch to the address in LR (return from exception)
    );
}

_Static_assert(SYSTICK_RELOAD_VALUE <= 0xFFFFFF, "SysTick reload value exceeds 24 bits");
_Static_assert(SYSTICK_RELOAD_VALUE != 0, "SysTick reload value must be greater than zero");
_Static_assert(M_CORE_CLOCK_HZ % M_TICK_RATE_HZ == 0, "M_CORE_CLOCK_HZ must be divisible by M_TICK_RATE_HZ for proper SysTick operation");

static void m_idle_task(void){
    for(;;){
        // loop forever
    }
}

static volatile uint32_t tick_count = 0;
static bool kernel_running = false;

void m_kernel_start(void) {
    if (task_count == 0) {
        // No tasks have been created, cannot start the kernel
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    setup_task_stack(M_MAX_TASKS, IDLE_PRIORITY, m_idle_task);
    current_tcb = &tcbs[M_MAX_TASKS];
    select_next_task();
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

static void wake_task(m_tcb_t *task_tcb, uint32_t wake_reason){
    task_tcb->wake_reason = wake_reason;
    task_tcb->addr_of_waiting = NULL;
    task_tcb->state = TASK_READY;
    if(task_tcb->priority < current_tcb->priority){
        SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
    }
}

void SysTick_Handler(void) {
    tick_count++; // Increment the global tick count on each SysTick interrupt
    for(uint32_t i = 0; i < task_count; i++){
        uint32_t primask = m_enter_critical_section();
        if(tcbs[i].state == TASK_BLOCKED && (m_kernel_get_tick_count() - tcbs[i].sleep_time > tcbs[i].num_of_ticks_asked)){
            wake_task(&tcbs[i], TIMED_OUT);
        }
        m_exit_critical_section(primask);
    }
    // Only the running task uses up its turn. It can already be 0 if this tick lands between m_task_yield clearing it and PendSV
    if (current_tcb->ticks_left_in_turn > 0) {
        current_tcb->ticks_left_in_turn--;
    }
    if (current_tcb->ticks_left_in_turn == 0) {
        SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; // Turn used up: trigger PendSV for context switching
    }
}

// caller must always be in a critical section to call this.
static void block_curr_task(void *what_to_wait_on, uint32_t num_of_ticks){
    current_tcb->sleep_time = m_kernel_get_tick_count();
    current_tcb->num_of_ticks_asked = num_of_ticks;
    current_tcb->state = TASK_BLOCKED;
    current_tcb->addr_of_waiting = what_to_wait_on;
    task_yield_work();
}

void m_task_delay(uint32_t ticks){
    if (!m_kernel_is_running() || __get_IPSR() != 0 || __get_PRIMASK()) {
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    if (ticks == 0){
        m_task_yield();
        return; // No delay needed for zero ticks
    }
    uint32_t primask = m_enter_critical_section();
    block_curr_task(NULL, ticks);
    m_exit_critical_section(primask);
}

uint32_t m_kernel_get_tick_count(void) {
    return tick_count;
}

bool m_kernel_is_running(void) {
    return kernel_running;
}

uint32_t m_enter_critical_section(void){
    uint32_t primask_val = __get_PRIMASK();
    __disable_irq();
    return primask_val;
}

void m_exit_critical_section(uint32_t primask_val){
    __set_PRIMASK(primask_val);
    __ISB(); // make cpu throw away what was fetched and start again with new PRIMASK
}

void m_sem_create(m_sem_t *sem, uint32_t count){
    if (sem == NULL){
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    sem->count = count;
}

// caller must be in crit section
// todo: understand the pointer stuff going on here lwk confused but its late. AGENTS IGNORE UNTIL SORTING TODOS.
static m_tcb_t* waiter_search(void *sem_addr){
    m_tcb_t *found_task = NULL;
    for (uint32_t i = 0; i < task_count; i++){
        if(tcbs[i].addr_of_waiting == sem_addr){
            if(found_task == NULL || (tcbs[i].priority < found_task->priority)){
                found_task = &tcbs[i];
            } else if(tcbs[i].priority == found_task->priority){
                if(m_kernel_get_tick_count() - tcbs[i].sleep_time > m_kernel_get_tick_count() - found_task->sleep_time){
                    found_task = &tcbs[i];
                }
            }
        }
    }
    return found_task;
}

bool m_sem_take(m_sem_t *sem, uint32_t timeout_ticks){
    if (sem == NULL || !m_kernel_is_running() || __get_IPSR() != 0 || __get_PRIMASK()){
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    uint32_t primask = m_enter_critical_section();
    if(sem->count > 0){
        sem->count--;
        m_exit_critical_section(primask);
        return true;
    } else if (timeout_ticks == 0){
        m_exit_critical_section(primask);
        return false;
    } else {
        block_curr_task(sem, timeout_ticks);
        m_exit_critical_section(primask);
    }
    if (current_tcb->wake_reason == OBTAINED){
        return true;
    }
    return false;
}

void m_sem_give(m_sem_t *sem){
    if (sem == NULL){
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    uint32_t primask = m_enter_critical_section();
    m_tcb_t *found_task = waiter_search(sem);
    if (found_task != NULL){
        wake_task(found_task, OBTAINED);
    } else {
        sem->count++;
    }
    m_exit_critical_section(primask);
}

void m_mutex_create(m_mutex_t *mutex){
    if (mutex == NULL){
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    mutex->owner = NULL;
}

bool m_mutex_lock(m_mutex_t *mutex, uint32_t timeout_ticks){
    if (mutex == NULL || !m_kernel_is_running() || __get_IPSR() != 0 || __get_PRIMASK() || mutex->owner == current_tcb){
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    uint32_t primask = m_enter_critical_section();
    if(mutex->owner == NULL){
        mutex->owner = current_tcb;
        m_exit_critical_section(primask);
        return true;
    } else if (timeout_ticks == 0){
        m_exit_critical_section(primask);
        return false;
    } else {
        block_curr_task(mutex, timeout_ticks);
        m_exit_critical_section(primask);
    }
    if (current_tcb->wake_reason == OBTAINED){
        return true;
    }
    return false;
}

void m_mutex_unlock(m_mutex_t *mutex){
    if (mutex == NULL || !m_kernel_is_running() || __get_IPSR() != 0 || !(mutex->owner == current_tcb)){
        __BKPT(0); // Trigger a breakpoint for debugging purposes
        while(1) {
            // Infinite loop to halt execution
        }
    }
    uint32_t primask = m_enter_critical_section();
    m_tcb_t *found_task = waiter_search(mutex);
    if(found_task != NULL){
        mutex->owner = found_task;
        wake_task(found_task, OBTAINED);
    } else {
        mutex->owner = NULL;
    }
    m_exit_critical_section(primask);
}