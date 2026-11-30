/**
 * @file clock.h
 * @brief System clock (48 MHz DFLL locked to the 32.768 kHz crystal) and
 *        1 ms SysTick timebase.
 */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdbool.h>
#include <stdint.h>

/* Nominal CPU / GCLK0 frequency. The real value is 1465 x 32768 Hz
 * = 48.005 MHz (+0.01 %), close enough for every divider in this project. */
#define CPU_CLOCK_HZ    48000000UL

typedef enum
{
    CLOCK_OK = 0,           /* DFLL48M closed-loop, fine-locked to XOSC32K   */
    CLOCK_NO_XOSC32K,       /* Crystal never started: DFLL left open-loop    */
    CLOCK_NO_LOCK           /* Crystal OK but DFLL did not report fine lock  */
} clock_status_t;

clock_status_t clock_init(void);
bool           clock_dfll_locked(void);

void     systick_init(void);
uint32_t millis(void);

#endif /* CLOCK_H */
