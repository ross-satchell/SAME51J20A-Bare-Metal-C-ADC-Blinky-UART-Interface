/**
 * @file app.h
 * @brief Application state shared between main.c (control loop) and cmd.c
 *        (UART command interpreter).
 */
#ifndef APP_H
#define APP_H

#include <stdbool.h>
#include <stdint.h>
#include "clock.h"

/* Defaults */
#define APP_DELAY_MIN_MS_DEFAULT    50U
#define APP_DELAY_MAX_MS_DEFAULT    1000U
#define APP_DELAY_START_MS          500U
#define APP_REPORT_MS_DEFAULT       100U
#define APP_REPORT_MS_MAX           60000U

typedef enum
{
    APP_MODE_AUTO = 0,      /* pot controls the blink rate                */
    APP_MODE_MANUAL         /* fixed delay set by the "delay" command     */
} app_mode_t;

typedef struct
{
    app_mode_t      mode;
    uint32_t        delay_ns;       /* LED half-period. ns so the log-rate
                                       integrator has enough resolution    */
    uint32_t        min_ms;
    uint32_t        max_ms;
    bool            invert;         /* false: higher voltage = faster      */
    uint32_t        report_ms;      /* min. time between reports, 0 = off  */
    uint16_t        adc_raw;        /* latest 16x averaged 12-bit reading  */
    bool            adc_valid;
    clock_status_t  clock;
} app_t;

extern app_t g_app;

uint32_t app_delay_ms(void);
void     app_apply_delay(void);     /* clamp delay to min..max, push to TC2 */
void     app_print_report(void);    /* "ADC=2048 (1650 mV) delay=500 ms"    */

#endif /* APP_H */
