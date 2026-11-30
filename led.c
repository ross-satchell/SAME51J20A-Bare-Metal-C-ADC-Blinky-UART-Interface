/**
 * @file led.c
 * @brief LED blink driven by TC2 -- no busy-wait delays.
 *
 * Hardware: PB23 --> R21 1k --> red LED D6 --> GND (active high).
 * PB23 has no TC waveform output on this device, so the TC2 interrupt
 * toggles the pin through PORT OUTTGL.
 *
 * TC2 runs in 16-bit MPWM mode: CC0 is TOP, the counter wraps to 0 at TOP
 * and raises OVF. One overflow = one LED toggle = one "delay".
 *
 *   f_TC  = 48 MHz / 1024 = 46875 Hz   (21.33 us per count)
 *   TOP   = delay_us * 46875 / 1e6 - 1 = delay_us * 3 / 64 - 1
 *
 * The new TOP is written in the ISR, right after the wrap, when COUNT is
 * ~0. That guarantees the new TOP is never below COUNT, so the counter can
 * never run past TOP to 0xFFFF. The cost is that a change takes effect at
 * the next LED edge, which at most is one half-period later.
 */
#include <stdbool.h>
#include "same51j20a.h"
#include "led.h"

#define LED_GROUP       1U                  /* Port B */
#define LED_PIN         23U
#define LED_MASK        (1UL << LED_PIN)

#define LED_TC          (TC2_REGS->COUNT16)

static volatile uint16_t s_next_top;
static uint16_t          s_cur_top;

static uint16_t delay_us_to_top(uint32_t delay_us)
{
    uint32_t counts = (delay_us * 3UL) / 64UL;      /* exact: 46875/1e6 = 3/64 */

    if (counts < 2UL)
    {
        counts = 2UL;
    }
    if (counts > 65536UL)
    {
        counts = 65536UL;
    }
    return (uint16_t)(counts - 1UL);
}

void led_init(uint32_t delay_us)
{
    /* GPIO: output, start off */
    PORT_REGS->GROUP[LED_GROUP].PORT_OUTCLR = LED_MASK;
    PORT_REGS->GROUP[LED_GROUP].PORT_DIRSET = LED_MASK;

    /* Clocks: APB bus clock + GCLK0 (48 MHz) as the TC2 core clock */
    MCLK_REGS->MCLK_APBBMASK |= MCLK_APBBMASK_TC2_Msk;
    GCLK_REGS->GCLK_PCHCTRL[TC2_GCLK_ID] = GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN_Msk;
    while ((GCLK_REGS->GCLK_PCHCTRL[TC2_GCLK_ID] & GCLK_PCHCTRL_CHEN_Msk) == 0U) { }

    LED_TC.TC_CTRLA = TC_CTRLA_SWRST_Msk;
    while ((LED_TC.TC_SYNCBUSY & TC_SYNCBUSY_SWRST_Msk) != 0U) { }

    LED_TC.TC_CTRLA = TC_CTRLA_MODE_COUNT16
                    | TC_CTRLA_PRESCALER_DIV1024
                    | TC_CTRLA_PRESCSYNC_PRESC;
    LED_TC.TC_WAVE  = TC_WAVE_WAVEGEN_MPWM;

    s_cur_top  = delay_us_to_top(delay_us);
    s_next_top = s_cur_top;
    LED_TC.TC_CC[0] = s_cur_top;
    while ((LED_TC.TC_SYNCBUSY & TC_SYNCBUSY_CC0_Msk) != 0U) { }

    LED_TC.TC_INTFLAG = TC_INTFLAG_OVF_Msk;
    LED_TC.TC_INTENSET = TC_INTENSET_OVF_Msk;
    NVIC_SetPriority(TC2_IRQn, 0U);             /* highest: keeps blink jitter-free */
    NVIC_EnableIRQ(TC2_IRQn);

    LED_TC.TC_CTRLA |= TC_CTRLA_ENABLE_Msk;
    while ((LED_TC.TC_SYNCBUSY & TC_SYNCBUSY_ENABLE_Msk) != 0U) { }
}

void led_set_delay_us(uint32_t delay_us)
{
    s_next_top = delay_us_to_top(delay_us);     /* 16-bit store: atomic */
}

void TC2_Handler(void)
{
    uint16_t top;

    LED_TC.TC_INTFLAG = TC_INTFLAG_OVF_Msk;
    PORT_REGS->GROUP[LED_GROUP].PORT_OUTTGL = LED_MASK;

    top = s_next_top;
    if (top != s_cur_top)
    {
        LED_TC.TC_CC[0] = top;
        s_cur_top = top;
    }
}
