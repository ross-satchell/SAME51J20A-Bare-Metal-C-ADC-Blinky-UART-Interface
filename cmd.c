/**
 * @file cmd.c
 * @brief UART command interpreter.
 *
 * Line rules: terminated by CR or LF (CRLF / LFCR count as one), echoed,
 * case-insensitive, max 64 characters, backspace / DEL supported.
 *
 * Commands:
 *   help              list commands
 *   status            show mode, delay, range, ADC, report interval, clock
 *   delay <ms>        manual mode, fixed half-period (must be within min..max)
 *   auto              back to pot control
 *   report <ms>|off   minimum time between change reports, or stop reporting
 *   min <ms>          lower delay limit
 *   max <ms>          upper delay limit
 *   invert            swap pot direction (higher voltage = slower)
 *   reset             software reset
 */
#include <stddef.h>
#include <stdint.h>
#include "same51j20a.h"
#include "app.h"
#include "cmd.h"
#include "led.h"
#include "uart.h"

static char    s_line[CMD_LINE_MAX + 1U];
static uint8_t s_len;
static bool    s_overflow;
static char    s_last_term;     /* CR or LF that ended the previous line */

/* ---------------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------------- */
static char to_lower(char c)
{
    return ((c >= 'A') && (c <= 'Z')) ? (char)(c + ('a' - 'A')) : c;
}

static bool str_eq(const char *a, const char *b)
{
    while ((*a != '\0') && (*a == *b))
    {
        a++;
        b++;
    }
    return *a == *b;
}

/* Strict decimal parse: digits only, no sign, no trailing junk, no overflow */
static bool parse_u32(const char *s, uint32_t *out)
{
    uint32_t v = 0U;

    if ((s == NULL) || (*s == '\0'))
    {
        return false;
    }
    while (*s != '\0')
    {
        uint32_t d;

        if ((*s < '0') || (*s > '9'))
        {
            return false;
        }
        d = (uint32_t)(*s - '0');
        if (v > ((UINT32_MAX - d) / 10U))
        {
            return false;
        }
        v = (v * 10U) + d;
        s++;
    }
    *out = v;
    return true;
}

static void print_ok_ms(const char *label, uint32_t ms)
{
    uart_puts("OK ");
    uart_puts(label);
    uart_putc('=');
    uart_put_u32(ms);
    uart_puts(" ms\r\n");
}

static void print_range_error(uint32_t lo, uint32_t hi)
{
    uart_puts("ERR value must be ");
    uart_put_u32(lo);
    uart_puts("..");
    uart_put_u32(hi);
    uart_puts(" ms\r\n");
}

/* ---------------------------------------------------------------------------
 * Command handlers
 * ------------------------------------------------------------------------- */
static void cmd_help(void)
{
    uart_puts("Commands (case-insensitive):\r\n"
              "  help             this list\r\n"
              "  status           show current settings\r\n"
              "  delay <ms>       fixed blink delay, disables pot control\r\n"
              "  auto             pot controls blink rate again\r\n"
              "  report <ms>|off  min. time between change reports\r\n"
              "  min <ms>         lower delay limit\r\n"
              "  max <ms>         upper delay limit\r\n"
              "  invert           swap pot direction\r\n"
              "  reset            software reset\r\n");
}

static void cmd_status(void)
{
    uart_puts("mode=");
    uart_puts((g_app.mode == APP_MODE_AUTO) ? "auto" : "manual");
    uart_puts(" invert=");
    uart_puts(g_app.invert ? "on" : "off");
    uart_puts("\r\ndelay=");
    uart_put_u32(app_delay_ms());
    uart_puts(" ms range=");
    uart_put_u32(g_app.min_ms);
    uart_puts("..");
    uart_put_u32(g_app.max_ms);
    uart_puts(" ms\r\n");

    if (g_app.adc_valid)
    {
        app_print_report();
    }

    uart_puts("report=");
    if (g_app.report_ms == 0U)
    {
        uart_puts("off");
    }
    else
    {
        uart_put_u32(g_app.report_ms);
        uart_puts(" ms");
    }

    uart_puts("\r\nclock=48 MHz ");
    if (g_app.clock == CLOCK_NO_XOSC32K)
    {
        uart_puts("open-loop (32 kHz crystal did not start)");
    }
    else if (clock_dfll_locked())
    {
        uart_puts("locked to 32.768 kHz crystal");
    }
    else
    {
        uart_puts("NOT locked");
    }

    uart_puts("\r\nuptime=");
    uart_put_u32(millis());
    uart_puts(" ms\r\n");
}

static void cmd_delay(const char *arg)
{
    uint32_t ms;

    if (!parse_u32(arg, &ms) || (ms < g_app.min_ms) || (ms > g_app.max_ms))
    {
        print_range_error(g_app.min_ms, g_app.max_ms);
        return;
    }
    g_app.mode     = APP_MODE_MANUAL;
    g_app.delay_ns = ms * 1000000UL;
    app_apply_delay();
    print_ok_ms("delay", ms);
}

static void cmd_report(const char *arg)
{
    uint32_t ms;

    if ((arg != NULL) && str_eq(arg, "off"))
    {
        g_app.report_ms = 0U;
        uart_puts("OK report=off\r\n");
        return;
    }
    if (!parse_u32(arg, &ms) || (ms < 1U) || (ms > APP_REPORT_MS_MAX))
    {
        print_range_error(1U, APP_REPORT_MS_MAX);
        return;
    }
    g_app.report_ms = ms;
    print_ok_ms("report", ms);
}

static void cmd_limit(const char *arg, bool is_min)
{
    uint32_t ms;
    uint32_t lo = is_min ? LED_DELAY_MIN_MS : (g_app.min_ms + 1U);
    uint32_t hi = is_min ? (g_app.max_ms - 1U) : LED_DELAY_MAX_MS;

    if (!parse_u32(arg, &ms) || (ms < lo) || (ms > hi))
    {
        print_range_error(lo, hi);
        return;
    }
    if (is_min)
    {
        g_app.min_ms = ms;
    }
    else
    {
        g_app.max_ms = ms;
    }
    app_apply_delay();      /* re-clamp the current delay into the new range */
    print_ok_ms(is_min ? "min" : "max", ms);
}

static void execute(char *line)
{
    char *cmd = line;
    char *arg = NULL;
    char *p;

    while (*cmd == ' ')
    {
        cmd++;
    }
    for (p = cmd; *p != '\0'; p++)
    {
        if (*p == ' ')
        {
            *p++ = '\0';
            while (*p == ' ')
            {
                p++;
            }
            arg = p;
            /* strip trailing spaces from the argument */
            for (p = arg; *p != '\0'; p++) { }
            while ((p > arg) && (p[-1] == ' '))
            {
                *--p = '\0';
            }
            break;
        }
    }

    if (*cmd == '\0')
    {
        return;
    }
    else if (str_eq(cmd, "help"))   { cmd_help(); }
    else if (str_eq(cmd, "status")) { cmd_status(); }
    else if (str_eq(cmd, "delay"))  { cmd_delay(arg); }
    else if (str_eq(cmd, "auto"))
    {
        g_app.mode = APP_MODE_AUTO;
        uart_puts("OK mode=auto\r\n");
    }
    else if (str_eq(cmd, "report")) { cmd_report(arg); }
    else if (str_eq(cmd, "min"))    { cmd_limit(arg, true); }
    else if (str_eq(cmd, "max"))    { cmd_limit(arg, false); }
    else if (str_eq(cmd, "invert"))
    {
        g_app.invert = !g_app.invert;
        uart_puts(g_app.invert ? "OK invert=on (higher voltage = slower)\r\n"
                               : "OK invert=off (higher voltage = faster)\r\n");
    }
    else if (str_eq(cmd, "reset"))
    {
        uart_puts("OK resetting\r\n");
        uart_flush();
        NVIC_SystemReset();
    }
    else
    {
        uart_puts("ERR unknown command '");
        uart_puts(cmd);
        uart_puts("', type help\r\n");
    }
}

/* ---------------------------------------------------------------------------
 * Line assembly -- called every pass of the main loop, never blocks
 * ------------------------------------------------------------------------- */
void cmd_task(void)
{
    char c;

    while (uart_getc(&c))
    {
        if ((c == '\r') || (c == '\n'))
        {
            /* Second half of a CRLF or LFCR pair: swallow it */
            if ((s_len == 0U) && !s_overflow && (s_last_term != '\0') && (s_last_term != c))
            {
                s_last_term = '\0';
                continue;
            }
            s_last_term = c;
            uart_puts("\r\n");

            if (s_overflow)
            {
                uart_puts("ERR line too long (max 64 characters)\r\n");
            }
            else
            {
                s_line[s_len] = '\0';
                execute(s_line);
            }
            s_len = 0U;
            s_overflow = false;
            continue;
        }

        s_last_term = '\0';

        if ((c == '\b') || (c == 0x7F))         /* backspace / DEL */
        {
            if ((s_len > 0U) && !s_overflow)
            {
                s_len--;
                uart_puts("\b \b");
            }
            continue;
        }

        if ((c < ' ') || (c > '~'))             /* ignore other control chars */
        {
            continue;
        }

        if (s_len < CMD_LINE_MAX)
        {
            s_line[s_len++] = to_lower(c);
            uart_putc(c);                       /* echo */
        }
        else
        {
            s_overflow = true;                  /* discard until end of line */
        }
    }
}

bool cmd_line_active(void)
{
    return (s_len > 0U) || s_overflow;
}
