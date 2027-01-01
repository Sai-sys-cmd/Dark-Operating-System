#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TIMER_HZ 100

struct datetime {
    int year, month, day;
    int hour, minute, second;
};

void timer_init(void);
uint64_t timer_ticks(void); // since boot, TIMER_HZ per second

void speaker_on(uint32_t frequency);
void speaker_off(void);

struct datetime clock_now(void); // from the battery-backed clock, usually UTC
