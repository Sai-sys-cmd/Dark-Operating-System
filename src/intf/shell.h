#pragma once

#include <stdbool.h>

// Reads commands from the keyboard and runs them, forever.
void shell_run(void *unused);

// For the `history` command. Returns NULL past the end.
const char *shell_history(int index);
