/**
 * @file main.c
 * @author Ross Satchell
 * @date 2026-11-30
 * @brief PyKit Explorer (ATSAME51J20A) bare-metal demo.
 *
 *  - Red LED D6 (PB23) blinks from TC2 interrupts, 50 % duty.
 *  - Pot on PB04 (ADC1/AIN6) is sampled at 100 Hz, 16x averaged.
 *  - RELATIVE control: pot above mid-scale speeds the blink up, below
 *    slows it down, a dead band around mid-scale holds the rate.
 *    The rate of change is LINEAR: each 10 ms step adds or subtracts a
 *    fixed number of ms (scaled by pot deflection), so 50->100 ms takes
 *    as long as 950->1000 ms.
 *  - ADC reading and delay are reported on SERCOM3 (PA22 TX) only when
 *    they change, rate-limited by the "report" interval.
 *  - Commands are received on PA23 (RX). Type "help".
 *
 * Everything is non-blocking: SysTick (1 ms) schedules the tasks, the CPU
 * sleeps (IDLE) between interrupts.
 */
#include <stdbool.h>
#include <stdint.h>
#include "same51j20a.h"
#include "adc.h"
#include "app.h"
#include "clock.h"
#include "cmd.h"
#include "led.h"
#include "uart.h"

/* --- Control tuning --------------------------------------------------- */
#define ADC_PERIOD_MS       10U         /* 100 Hz sample / control rate      */
#define ADC_MID             2048
#define ADC_DEADBAND        205         /* +/-5 % of full scale (~165 mV)    */
#define ADC_SPAN            (2048 - ADC_DEADBAND)

/* At full pot deflection the delay sweeps the whole min..max range in
 * SWEEP_STEPS control steps: 200 x 10 ms = ~2 s. With the default 50..1000
 * range that is 4.75 ms per step. Smaller deflections scale the step
 * linearly down to zero at the dead band edge. */
#define SWEEP_STEPS         200U

/* --- Reporting --------------------------------------------------------- */
#define ADC_REPORT_HYST     4U          /* counts: ignore LSB noise          */

app_t g_app =
{
    .mode      = APP_MODE_AUTO,
    .delay_ns  = APP_DELAY_START_MS * 1000000UL,
    .min_ms    = APP_DELAY_MIN_MS_DEFAULT,
    .max_ms    = APP_DELAY_MAX_MS_DEFAULT,
    .invert    = false,
    .report_ms = APP_REPORT_MS_DEFAULT,
    .adc_raw   = 0U,
    .adc_valid = false,
    .clock     = CLOCK_OK,
};

/* ---------------------------------------------------------------------------
 * Shared helpers (declared in app.h)
 * ------------------------------------------------------------------------- */
uint32_t app_delay_ms(void)
{
    return (g_app.delay_ns + 500000UL) / 1000000UL;
}

void app_apply_delay(void)
{
    uint32_t lo = g_app.min_ms * 1000000UL;
    uint32_t hi = g_app.max_ms * 1000000UL;

    if (g_app.delay_ns < lo)
    {
        g_app.delay_ns = lo;
    }
    if (g_app.delay_ns > hi)
    {
        g_app.delay_ns = hi;
    }
    led_set_delay_us(g_app.delay_ns / 1000UL);
}

void app_print_report(void)
{
    uart_puts("ADC=");
    uart_put_u32(g_app.adc_raw);
    uart_puts(" (");
    uart_put_u32(adc_to_mv(g_app.adc_raw));
    uart_puts(" mV) delay=");
    uart_put_u32(app_delay_ms());
    uart_puts(" ms\r\n");
}

/* ---------------------------------------------------------------------------
 * Control: one step per ADC sample
 * ------------------------------------------------------------------------- */
static void control_step(uint16_t raw)
{
    int32_t  dev = (int32_t)raw - ADC_MID;
    uint32_t mag;
    uint32_t step_max_us;
    uint32_t step_ns;

    if (g_app.invert)
    {
        dev = -dev;
    }

    mag = (uint32_t)((dev < 0) ? -dev : dev);
    if (mag <= (uint32_t)ADC_DEADBAND)
    {
        return;                                 /* dead band: hold rate */
    }
    mag -= (uint32_t)ADC_DEADBAND;
    if (mag > (uint32_t)ADC_SPAN)
    {
        mag = (uint32_t)ADC_SPAN;
    }

    /* Additive update = linear integration. Worked in us so every
     * intermediate fits 32 bits: max 6985 us x 1843 = 12.9e6. */
    step_max_us = ((g_app.max_ms - g_app.min_ms) * 1000UL) / SWEEP_STEPS;
    step_ns     = ((step_max_us * mag) / (uint32_t)ADC_SPAN) * 1000UL;

    if (dev > 0)
    {
        /* higher voltage: faster. Guard the unsigned subtraction; the
         * clamp in app_apply_delay() lifts it back up to min_ms. */
        g_app.delay_ns = (g_app.delay_ns > step_ns) ? (g_app.delay_ns - step_ns) : 0U;
    }
    else
    {
        g_app.delay_ns += step_ns;              /* lower voltage: slower  */
    }

    app_apply_delay();
}

static void adc_task(void)
{
    uint16_t raw;

    if (adc_read(&raw))
    {
        g_app.adc_raw   = raw;
        g_app.adc_valid = true;
        if (g_app.mode == APP_MODE_AUTO)
        {
            control_step(raw);
        }
    }
    adc_start();                                /* result collected next tick */
}

/* ---------------------------------------------------------------------------
 * Report on change, at most once per report_ms. Held back while the user
 * is typing so reports do not interleave with the echoed command line.
 * ------------------------------------------------------------------------- */
static void report_task(uint32_t now)
{
    static bool     s_first = true;
    static uint16_t s_last_adc;
    static uint32_t s_last_delay;
    static uint32_t s_last_time;
    uint32_t delay_ms;
    uint16_t adc_diff;

    if ((g_app.report_ms == 0U) || !g_app.adc_valid || cmd_line_active())
    {
        return;
    }
    if (!s_first && ((uint32_t)(now - s_last_time) < g_app.report_ms))
    {
        return;
    }

    delay_ms = app_delay_ms();
    adc_diff = (g_app.adc_raw > s_last_adc) ? (uint16_t)(g_app.adc_raw - s_last_adc)
                                            : (uint16_t)(s_last_adc - g_app.adc_raw);

    if (s_first || (adc_diff >= ADC_REPORT_HYST) || (delay_ms != s_last_delay))
    {
        app_print_report();
        s_first      = false;
        s_last_adc   = g_app.adc_raw;
        s_last_delay = delay_ms;
        s_last_time  = now;
    }
}

static void print_banner(void)
{
    uart_puts("\r\nPyKit Explorer bare-metal demo (ATSAME51J20A)\r\n");
    switch (g_app.clock)
    {
        case CLOCK_OK:
            uart_puts("clock: 48 MHz DFLL locked to 32.768 kHz crystal\r\n");
            break;
        case CLOCK_NO_XOSC32K:
            uart_puts("WARNING: 32.768 kHz crystal did not start, DFLL open-loop\r\n");
            break;
        default:
            uart_puts("WARNING: DFLL did not lock to the 32.768 kHz crystal\r\n");
            break;
    }
    uart_puts("type 'help' for commands\r\n");
}

int main(void)
{
    uint32_t t_adc;

    /* The generated Reset_Handler does not call SystemInit(), so the CMSIS
     * FPU-access + CMCC cache setup in system_same51j20a.c would never run.
     * Safe to call again if a future startup file does call it. */
    SystemInit();

    g_app.clock = clock_init();
    systick_init();
    led_init(g_app.delay_ns / 1000UL);
    adc_init();
    uart_init();

    /* WFI sleep mode = IDLE (CPU halted, all peripherals keep running).
     * Read back before the first WFI, as the datasheet requires. */
    PM_REGS->PM_SLEEPCFG = PM_SLEEPCFG_SLEEPMODE_IDLE;
    while (PM_REGS->PM_SLEEPCFG != PM_SLEEPCFG_SLEEPMODE_IDLE) { }

    print_banner();

    t_adc = millis();
    while (1)
    {
        uint32_t now = millis();

        if ((uint32_t)(now - t_adc) >= ADC_PERIOD_MS)
        {
            t_adc += ADC_PERIOD_MS;
            adc_task();
        }
        cmd_task();
        report_task(now);

        __WFI();    /* wake on SysTick, UART or TC2 interrupt */
    }

    return 0;
}
