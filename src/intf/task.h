#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "buffer.h"
#include "fs.h"
#include "interrupts.h"

#define MAX_TASKS 32
#define TASK_NAME_MAX 32

enum task_state {
    TASK_FREE, // unused slot
    TASK_READY,
    TASK_RUNNING,
    TASK_SLEEPING,
    TASK_BLOCKED,
    TASK_DEAD, // finished, waiting for its memory to be freed
};

struct task {
    int id;
    char name[TASK_NAME_MAX];
    enum task_state state;
    bool killed;               // ends the next time the scheduler sees it
    bool essential;            // can't be killed
    struct registers *context; // saved registers, on the task's own stack
    void *stack;
    void (*entry)(void*);
    void *argument;
    uint64_t wake_at;  // when sleeping: tick to continue at
    void *waiting_for; // when blocked: what task_wake() has to be called with
    uint64_t ticks;    // CPU time used

    // While running a program (see program.c)
    const char *program;   // its name
    uint64_t space;        // its address space, or 0
    uint64_t kernel_stack; // where the kernel continues when it's interrupted

    // For commands
    char directory[FS_PATH_MAX];
    struct buffer *input;  // from a pipe, or NULL
    struct buffer *output; // to a pipe or file, or NULL for the screen
};

void tasks_init(void); // turns the code that is running into task 0
int task_create(const char *name, void (*entry)(void*), void *argument); // 0 on failure
int task_slots_left(void);
void task_exit(void) __attribute__((noreturn));
bool task_kill(int id);
void task_wait(int id);
void task_yield(void);
void task_sleep(uint32_t milliseconds);
struct task *task_current(void);
void task_cleanup(void); // frees what finished tasks leave behind

// Copies the next task with an id above `after`. Returns false at the end.
bool task_next(int after, struct task *result);

// Waiting for something another task or an interrupt will announce. Call with
// interrupts off, in a loop that checks the condition.
void task_block(void *reason);
void task_wake(void *reason);

// The command Ctrl+C should stop, or 0
void task_set_foreground(int id);
bool task_is_foreground(void); // whether that is the current task
bool task_interrupt_foreground(void);

// Between these two no other task runs, so shared data can be changed safely.
// Interrupts still happen. Pairs can be nested.
void preempt_disable(void);
void preempt_enable(void);

struct registers *task_schedule(struct registers *regs);
