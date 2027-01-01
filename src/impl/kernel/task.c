#include "task.h"
#include "memory.h"
#include "panic.h"
#include "string.h"
#include "timer.h"

// One guard page, which faults if the stack overflows, then the stack itself
#define STACK_PAGES 8
#define STACK_ALLOCATION (STACK_PAGES + 1)

#define FLAGS_INTERRUPTS_ON 0x202

static struct task tasks[MAX_TASKS];
static struct task *current = &tasks[0];
static int next_id = 1;
static int foreground = 0;
static volatile int preempt_depth = 0;

struct task *task_current(void) {
    return current;
}

void preempt_disable(void) {
    preempt_depth++;
    asm volatile ("" : : : "memory"); // keep the compiler from moving code out
}

void preempt_enable(void) {
    asm volatile ("" : : : "memory");
    preempt_depth--;
}

void tasks_init(void) {
    current->state = TASK_RUNNING;
    current->essential = true;
    str_copy(current->name, "idle", TASK_NAME_MAX);
    str_copy(current->directory, "/", FS_PATH_MAX);
}

static struct task *task_find(int id) {
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state != TASK_FREE && tasks[i].id == id) {
            return &tasks[i];
        }
    }
    return NULL;
}

static void task_start(void) {
    current->entry(current->argument);
    task_exit();
}

int task_create(const char *name, void (*entry)(void*), void *argument) {
    int id = 0;

    preempt_disable();
    task_cleanup();

    struct task *task = NULL;
    for (int i = 0; i < MAX_TASKS && !task; i++) {
        if (tasks[i].state == TASK_FREE) {
            task = &tasks[i];
        }
    }

    char *stack = task ? pages_alloc(STACK_ALLOCATION) : NULL;
    if (stack && !paging_set_guard(stack, true)) {
        pages_free(stack, STACK_ALLOCATION);
        stack = NULL;
    }

    if (stack) {
        id = next_id++;
        *task = (struct task) {
            .id = id,
            .stack = stack,
            .entry = entry,
            .argument = argument,
        };
        str_copy(task->name, name, TASK_NAME_MAX);
        str_copy(task->directory, current->directory, FS_PATH_MAX);

        // Build the stack the task would have if it had been interrupted right
        // before its first instruction. The scheduler can then just resume it.
        uint64_t *top = (uint64_t*) (stack + STACK_ALLOCATION * PAGE_SIZE) - 2;
        top[0] = 0; // no return address; ends the backtrace
        task->context = (struct registers*) top - 1;
        *task->context = (struct registers) {
            .rip = (uint64_t) task_start,
            .cs = KERNEL_CODE,
            .rflags = FLAGS_INTERRUPTS_ON,
            .rsp = (uint64_t) top,
            .ss = KERNEL_DATA,
        };
        task->state = TASK_READY; // last, as this is what the scheduler looks at
    }
    preempt_enable();

    return id;
}

int task_slots_left(void) {
    int count = 0;

    preempt_disable();
    task_cleanup();
    for (int i = 0; i < MAX_TASKS; i++) {
        count += tasks[i].state == TASK_FREE;
    }
    preempt_enable();
    return count;
}

static void task_finish(struct task *task) {
    task->state = TASK_DEAD;
    if (foreground == task->id) {
        foreground = 0;
    }
    task_wake(task);
}

// Runs inside the timer or yield interrupt, on the current task's stack.
struct registers *task_schedule(struct registers *regs) {
    if (regs->vector != VECTOR_YIELD) {
        current->ticks++;
    }
    if (preempt_depth > 0) {
        return regs;
    }

    current->context = regs;
    if (current->state == TASK_RUNNING) {
        current->state = TASK_READY;
    }

    // Take turns, starting after the current task. Task 0 only runs when
    // nothing else can.
    struct task *next = &tasks[0];
    int start = current - tasks;

    for (int i = 1; i <= MAX_TASKS; i++) {
        struct task *task = &tasks[(start + i) % MAX_TASKS];

        if (task->state == TASK_FREE || task->state == TASK_DEAD || task == &tasks[0]) {
            continue;
        }
        if (task->killed) {
            // Safe, because a task is never switched out while it is changing
            // shared data: preempt_depth would have been above 0.
            task_finish(task);
            i = 0; // start over, since this may have woken a task we passed
            continue;
        }
        if (task->state == TASK_SLEEPING && timer_ticks() >= task->wake_at) {
            task->state = TASK_READY;
        }
        if (task->state == TASK_READY) {
            next = task;
            break;
        }
    }

    current = next;
    current->state = TASK_RUNNING;
    paging_switch(current->space);
    gdt_set_kernel_stack(current->kernel_stack);
    return current->context;
}

void task_yield(void) {
    if (preempt_depth > 0) {
        panic("tried to switch tasks while preemption is off");
    }
    asm volatile ("int %0" : : "i"(VECTOR_YIELD) : "memory");
}

void task_sleep(uint32_t milliseconds) {
    uint64_t ticks = ((uint64_t) milliseconds * TIMER_HZ + 999) / 1000;
    uint64_t flags = interrupts_save();

    current->wake_at = timer_ticks() + ticks;
    current->state = TASK_SLEEPING;
    task_yield();
    interrupts_restore(flags);
}

void task_block(void *reason) {
    current->waiting_for = reason;
    current->state = TASK_BLOCKED;
    task_yield();
}

void task_wake(void *reason) {
    uint64_t flags = interrupts_save();
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == TASK_BLOCKED && tasks[i].waiting_for == reason) {
            tasks[i].state = TASK_READY;
        }
    }
    interrupts_restore(flags);
}

void task_exit(void) {
    current->killed = true;
    while (true) {
        task_yield();
    }
}

bool task_kill(int id) {
    uint64_t flags = interrupts_save();
    struct task *task = task_find(id);
    bool possible = task && !task->essential && task->state != TASK_DEAD;

    if (possible) {
        task->killed = true;
    }
    interrupts_restore(flags);
    return possible;
}

void task_wait(int id) {
    uint64_t flags = interrupts_save();
    struct task *task;

    while ((task = task_find(id)) && task->state != TASK_DEAD) {
        task_block(task);
    }
    interrupts_restore(flags);
}

void task_cleanup(void) {
    preempt_disable();
    for (int i = 0; i < MAX_TASKS; i++) {
        struct task *task = &tasks[i];

        if (task->state == TASK_DEAD && task != current) {
            paging_set_guard(task->stack, false);
            pages_free(task->stack, STACK_ALLOCATION);
            heap_free_owned_by(task->id);
            if (task->space) {
                paging_destroy(task->space);
            }
            task->state = TASK_FREE;
        }
    }
    preempt_enable();
}

bool task_next(int after, struct task *result) {
    struct task *best = NULL;

    preempt_disable();
    for (int i = 0; i < MAX_TASKS; i++) {
        struct task *task = &tasks[i];
        bool alive = task->state != TASK_FREE && task->state != TASK_DEAD;

        if (alive && task->id > after && (!best || task->id < best->id)) {
            best = task;
        }
    }
    if (best) {
        *result = *best;
    }
    preempt_enable();

    return best != NULL;
}

void task_set_foreground(int id) {
    foreground = id;
}

bool task_is_foreground(void) {
    return foreground == current->id;
}

bool task_interrupt_foreground(void) {
    return foreground && task_kill(foreground);
}
