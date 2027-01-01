#pragma once

#include "interrupts.h"

// Stops everything and shows what went wrong.
void panic(const char *message) __attribute__((noreturn));
void panic_exception(struct registers *regs) __attribute__((noreturn));
