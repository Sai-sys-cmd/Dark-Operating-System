#pragma once

#include <stdbool.h>

struct command {
    const char *name;
    const char *arguments;
    const char *help;
    int (*run)(int argc, char **argv); // returns 0 if it worked
    bool in_shell;    // changes the shell itself, so runs in its task
    bool full_screen; // takes over the screen and keyboard
};

struct command_group {
    const char *name;
    const struct command *commands; // ends with a NULL name
};

extern const struct command_group command_groups[]; // ends with a NULL name

const struct command *command_find(const char *name); // built in, or a program
void print_system_information(void);

int selftest_run(void); // selftest.c
