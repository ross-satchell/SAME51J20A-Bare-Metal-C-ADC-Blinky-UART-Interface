/**
 * @file uart.c
 * @brief Interrupt-driven USART on SERCOM3.
 *
 * Pin mapping (peripheral function C):
 *   PA22 = SERCOM3 PAD0 -> TX   (TXPO = 0, TX must be on PAD0)
 *   PA23 = SERCOM3 PAD1 -> RX   (RXPO = 1)
 * SERCOM5 also reaches these pins (function D) but puts PA22 on PAD1,
 * which cannot be TX -- so SERCOM3 is the only valid choice.
 *
 * TX: ring buffer drained by the DRE interrupt. uart_putc() only waits if
 *     the 1 KB buffer is completely full (LED timing is unaffected: it is
 *     interrupt driven).
 * RX: RXC interrupt fills a ring buffer, main loop drains it.
 */
#include "same51j20a.h"
#include "clock.h"
#include "uart.h"

#define USART           (SERCOM3_REGS->USART_INT)

/* Arithmetic baud generator, 16x oversampling:
 *   BAUD = 65536 * (1 - 16 * f_baud / f_ref)  = 63019 for 115200 @ 48 MHz
 * Computed at compile time, no runtime division. */
#define UART_BAUD_REG   ((uint16_t)(65536ULL - ((65536ULL * 16ULL * UART_BAUD + (CPU_CLOCK_HZ / 2ULL)) \
                                                / CPU_CLOCK_HZ)))

#define TX_BUF_SIZE     1024U   /* power of two */
#define RX_BUF_SIZE     128U    /* power of two */

static volatile char     s_tx_buf[TX_BUF_SIZE];
static volatile uint16_t s_tx_head;     /* written by main */
static volatile uint16_t s_tx_tail;     /* written by ISR  */

static volatile char     s_rx_buf[RX_BUF_SIZE];
static volatile uint16_t s_rx_head;     /* written by ISR  */
static volatile uint16_t s_rx_tail;     /* written by main */

void uart_init(void)
{
    /* Pins: PA22 even -> PMUXE, PA23 odd -> PMUXO, both in PMUX[11] */
    PORT_REGS->GROUP[0].PORT_PMUX[11] = (uint8_t)(PORT_PMUX_PMUXE(MUX_PA22C_SERCOM3_PAD0)
                                                  | PORT_PMUX_PMUXO(MUX_PA23C_SERCOM3_PAD1));
    PORT_REGS->GROUP[0].PORT_PINCFG[22] = PORT_PINCFG_PMUXEN_Msk;
    PORT_REGS->GROUP[0].PORT_PINCFG[23] = PORT_PINCFG_PMUXEN_Msk;

    /* Clocks */
    MCLK_REGS->MCLK_APBBMASK |= MCLK_APBBMASK_SERCOM3_Msk;
    GCLK_REGS->GCLK_PCHCTRL[SERCOM3_GCLK_ID_CORE] = GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN_Msk;
    while ((GCLK_REGS->GCLK_PCHCTRL[SERCOM3_GCLK_ID_CORE] & GCLK_PCHCTRL_CHEN_Msk) == 0U) { }

    USART.SERCOM_CTRLA = SERCOM_USART_INT_CTRLA_SWRST_Msk;
    while ((USART.SERCOM_SYNCBUSY & SERCOM_USART_INT_SYNCBUSY_SWRST_Msk) != 0U) { }

    /* Async, internal clock, LSB first, 16x arithmetic sampling, no parity */
    USART.SERCOM_CTRLA = SERCOM_USART_INT_CTRLA_MODE_USART_INT_CLK
                       | SERCOM_USART_INT_CTRLA_DORD_Msk
                       | SERCOM_USART_INT_CTRLA_SAMPR(0U)
                       | SERCOM_USART_INT_CTRLA_TXPO_PAD0
                       | SERCOM_USART_INT_CTRLA_RXPO_PAD1;

    /* 8 data bits, 1 stop bit, TX + RX on */
    USART.SERCOM_CTRLB = SERCOM_USART_INT_CTRLB_CHSIZE_8_BIT
                       | SERCOM_USART_INT_CTRLB_TXEN_Msk
                       | SERCOM_USART_INT_CTRLB_RXEN_Msk;
    while ((USART.SERCOM_SYNCBUSY & SERCOM_USART_INT_SYNCBUSY_CTRLB_Msk) != 0U) { }

    USART.SERCOM_BAUD = UART_BAUD_REG;

    USART.SERCOM_INTENSET = SERCOM_USART_INT_INTENSET_RXC_Msk;
    NVIC_SetPriority(SERCOM3_0_IRQn, 1U);   /* DRE */
    NVIC_SetPriority(SERCOM3_2_IRQn, 1U);   /* RXC */
    NVIC_EnableIRQ(SERCOM3_0_IRQn);
    NVIC_EnableIRQ(SERCOM3_2_IRQn);

    USART.SERCOM_CTRLA |= SERCOM_USART_INT_CTRLA_ENABLE_Msk;
    while ((USART.SERCOM_SYNCBUSY & SERCOM_USART_INT_SYNCBUSY_ENABLE_Msk) != 0U) { }
}

/* ---------------------------------------------------------------------------
 * TX
 * ------------------------------------------------------------------------- */
void uart_putc(char c)
{
    uint16_t next = (uint16_t)((s_tx_head + 1U) & (TX_BUF_SIZE - 1U));

    while (next == s_tx_tail) { }   /* buffer full: wait for the ISR to drain */

    s_tx_buf[s_tx_head] = c;
    s_tx_head = next;
    USART.SERCOM_INTENSET = SERCOM_USART_INT_INTENSET_DRE_Msk;
}

void uart_puts(const char *s)
{
    while (*s != '\0')
    {
        uart_putc(*s++);
    }
}

/* Hand-written decimal formatter: no printf, no division by 64-bit. */
void uart_put_u32(uint32_t value)
{
    char digits[10];
    uint8_t n = 0U;

    do
    {
        digits[n++] = (char)('0' + (value % 10U));
        value /= 10U;
    } while (value != 0U);

    while (n > 0U)
    {
        uart_putc(digits[--n]);
    }
}

/* Wait until every queued byte has left the shift register (used before reset). */
void uart_flush(void)
{
    while (s_tx_head != s_tx_tail) { }
    while ((USART.SERCOM_INTFLAG & SERCOM_USART_INT_INTFLAG_TXC_Msk) == 0U) { }
}

void SERCOM3_0_Handler(void)    /* DRE: data register empty */
{
    if (s_tx_tail != s_tx_head)
    {
        USART.SERCOM_DATA = (uint8_t)s_tx_buf[s_tx_tail];
        s_tx_tail = (uint16_t)((s_tx_tail + 1U) & (TX_BUF_SIZE - 1U));
    }
    else
    {
        USART.SERCOM_INTENCLR = SERCOM_USART_INT_INTENCLR_DRE_Msk;
    }
}

/* ---------------------------------------------------------------------------
 * RX
 * ------------------------------------------------------------------------- */
bool uart_getc(char *c)
{
    if (s_rx_tail == s_rx_head)
    {
        return false;
    }
    *c = s_rx_buf[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1U) & (RX_BUF_SIZE - 1U));
    return true;
}

void SERCOM3_2_Handler(void)    /* RXC: receive complete */
{
    uint16_t status = USART.SERCOM_STATUS;
    char     c      = (char)USART.SERCOM_DATA;     /* reading DATA clears RXC */
    uint16_t next;

    if ((status & (SERCOM_USART_INT_STATUS_FERR_Msk
                   | SERCOM_USART_INT_STATUS_BUFOVF_Msk
                   | SERCOM_USART_INT_STATUS_PERR_Msk)) != 0U)
    {
        USART.SERCOM_STATUS = status;               /* write-1-to-clear */
        if ((status & SERCOM_USART_INT_STATUS_FERR_Msk) != 0U)
        {
            return;                                 /* framing error: drop byte */
        }
    }

    next = (uint16_t)((s_rx_head + 1U) & (RX_BUF_SIZE - 1U));
    if (next != s_rx_tail)                          /* drop if buffer full */
    {
        s_rx_buf[s_rx_head] = c;
        s_rx_head = next;
    }
}
