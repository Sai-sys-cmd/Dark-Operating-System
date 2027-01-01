#pragma once

#include <stdbool.h>

// Keys that aren't characters
enum {
    KEY_ESCAPE = 27,
    KEY_UP = 256,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_DELETE,
};

// What holding ctrl and pressing a letter produces
#define CTRL(letter) ((letter) & 0x1F)

// Physical keys, for keyboard_is_down(). Extended keys have 0x80 added.
enum {
    SCANCODE_W = 0x11,
    SCANCODE_I = 0x17,
    SCANCODE_S = 0x1F,
    SCANCODE_K = 0x25,
    SCANCODE_UP = 0x48 | 0x80,
    SCANCODE_DOWN = 0x50 | 0x80,
};

void keyboard_init(void);
int keyboard_read(void);     // waits for a key
int keyboard_try_read(void); // returns 0 if nothing was pressed
bool keyboard_is_down(int scancode);

// Adds a key as if it was typed. The serial port uses this.
void keyboard_push(int key);
