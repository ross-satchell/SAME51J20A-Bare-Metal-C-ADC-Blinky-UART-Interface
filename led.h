/**
 * @file led.h
 * @brief Red LED D6 on PB23, blinked by TC2 in hardware-timed mode.
 */
#ifndef LED_H
#define LED_H

#include <stdint.h>

/* TC2 clock = 48 MHz / 1024 = 46875 Hz, 16-bit counter.
 * Longest half-period = 65536 / 46875 Hz = 1398 ms. */
#define LED_DELAY_MIN_MS    1U
#define LED_DELAY_MAX_MS    1398U

void led_init(uint32_t delay_us);
void led_set_delay_us(uint32_t delay_us);

#endif /* LED_H */
