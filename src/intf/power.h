#pragma once

void power_off(void); // returns if this machine doesn't support it
void power_restart(void) __attribute__((noreturn));
