#pragma once

// The first serial port. Everything printed is copied to it, and anything
// received on it counts as typing, so DarkOS can be used over a serial cable.
// That is also how the tests drive it.

void serial_init(void);
void serial_enable_input(void);
void serial_write(char character);
void serial_write_str(const char *str);
