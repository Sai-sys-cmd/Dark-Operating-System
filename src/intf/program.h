#pragma once

#include <stddef.h>
#include <stdint.h>
#include "interrupts.h"
#include "multiboot.h"

// Programs are ELF files that run without the kernel's privileges. The CPU
// stops them from touching hardware or memory that isn't theirs, so for
// everything else they have to ask the kernel (see syscall.h).

void programs_install(const struct multiboot_info *info); // puts them in /bin

// Runs a program in the current task and returns its exit status
int program_run(const char *path, int argc, char **argv);

struct program {
    uint64_t space; // address space with the program in it
    uint64_t entry; // where it starts
};

// Returns an error message, or NULL if it worked. Never trusts the file.
const char *program_load(const char *data, size_t length, struct program *program);

void program_exit(int status) __attribute__((noreturn));
void program_fault(struct registers *regs) __attribute__((noreturn));
void syscall_handle(struct registers *regs);
