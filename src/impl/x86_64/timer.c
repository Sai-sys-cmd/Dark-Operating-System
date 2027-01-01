#include "timer.h"
#include "interrupts.h"
#include "port.h"

#define PIT_FREQUENCY 1193182
#define PIT_CHANNEL_TIMER 0x40
#define PIT_CHANNEL_SPEAKER 0x42
#define PIT_COMMAND 0x43
#define SPEAKER_CONTROL 0x61

#define CMOS_INDEX 0x70
#define CMOS_DATA 0x71

static volatile uint64_t ticks = 0;

static void timer_tick(void) {
    ticks++;
}

void timer_init(void) {
    uint16_t divisor = PIT_FREQUENCY / TIMER_HZ;

    outb(PIT_COMMAND, 0x34); // channel 0, repeating
    outb(PIT_CHANNEL_TIMER, divisor & 0xFF);
    outb(PIT_CHANNEL_TIMER, divisor >> 8);
    irq_register(IRQ_TIMER, timer_tick);
}

uint64_t timer_ticks(void) {
    return ticks;
}

void speaker_on(uint32_t frequency) {
    uint16_t divisor = PIT_FREQUENCY / frequency;

    outb(PIT_COMMAND, 0xB6); // channel 2, square wave
    outb(PIT_CHANNEL_SPEAKER, divisor & 0xFF);
    outb(PIT_CHANNEL_SPEAKER, divisor >> 8);
    outb(SPEAKER_CONTROL, inb(SPEAKER_CONTROL) | 3);
}

void speaker_off(void) {
    outb(SPEAKER_CONTROL, inb(SPEAKER_CONTROL) & ~3);
}

static uint8_t cmos_read(uint8_t index) {
    outb(CMOS_INDEX, index);
    return inb(CMOS_DATA);
}

static struct datetime clock_read_raw(void) {
    while (cmos_read(0x0A) & 0x80); // wait out an update in progress

    return (struct datetime) {
        .second = cmos_read(0x00),
        .minute = cmos_read(0x02),
        .hour = cmos_read(0x04),
        .day = cmos_read(0x07),
        .month = cmos_read(0x08),
        .year = cmos_read(0x09),
    };
}

static int from_bcd(int value) {
    return (value >> 4) * 10 + (value & 0x0F);
}

struct datetime clock_now(void) {
    // Two tasks reading at once would mix up the index register
    uint64_t flags = interrupts_save();
    struct datetime now = clock_read_raw();
    struct datetime again = clock_read_raw();

    // Read until two in a row match, in case the clock ticked half way through
    while (now.second != again.second || now.minute != again.minute || now.hour != again.hour) {
        now = again;
        again = clock_read_raw();
    }

    uint8_t format = cmos_read(0x0B);
    interrupts_restore(flags);

    bool pm = now.hour & 0x80;
    now.hour &= 0x7F;

    if (!(format & 0x04)) {
        now.second = from_bcd(now.second);
        now.minute = from_bcd(now.minute);
        now.hour = from_bcd(now.hour);
        now.day = from_bcd(now.day);
        now.month = from_bcd(now.month);
        now.year = from_bcd(now.year);
    }

    if (!(format & 0x02)) { // 12 hour clock
        now.hour = now.hour % 12 + (pm ? 12 : 0);
    }

    now.year += 2000;
    return now;
}
