/**
 * @file clock.c
 * @brief System clock and SysTick timebase.
 *
 * Out of reset the SAME51 runs from the DFLL48M in OPEN-LOOP mode (factory
 * trimmed, a few percent of drift over temperature). This file closes the
 * loop on the 32.768 kHz crystal Y1 (PA00/PA01):
 *
 *   XOSC32K --> GCLK3 --> DFLL48M reference   (x1465 = 48.005 MHz)
 *   DFLL48M --> GCLK0 --> CPU / MCLK and every peripheral in this project
 *
 * Reconfiguring the DFLL while the CPU runs from it is not allowed, so the
 * CPU is parked on the internal OSCULP32K for the few microseconds it takes.
 */
#include "same51j20a.h"
#include "clock.h"

#define DFLL_MUL                1465U       /* 48 MHz / 32.768 kHz, rounded   */

/* Poll limits for oscillators that might never start. These are iteration
 * counts, not time: they only exist so a dead crystal does not hang boot. */
#define XOSC32K_TIMEOUT         20000000UL  /* ~2-4 s at 48 MHz               */
#define DFLL_RDY_TIMEOUT        5000UL      /* CPU is at 32 kHz here: ~1 s    */
#define DFLL_LOCK_TIMEOUT       20000000UL  /* ~2-4 s at 48 MHz               */

static volatile uint32_t s_ms;

clock_status_t clock_init(void)
{
    uint32_t t;
    bool dfll_ready = true;

    /* Flash wait states: 1 WS covers 48 MHz at 3.3 V. More is always safe. */
    NVMCTRL_REGS->NVMCTRL_CTRLA = (uint16_t)((NVMCTRL_REGS->NVMCTRL_CTRLA & ~NVMCTRL_CTRLA_RWS_Msk)
                                             | NVMCTRL_CTRLA_RWS(1U));

    /* 1. Start the 32.768 kHz crystal. ONDEMAND is left at 0 so it runs
     *    continuously instead of waiting for a peripheral to request it. */
    OSC32KCTRL_REGS->OSC32KCTRL_XOSC32K = (uint16_t)(OSC32KCTRL_XOSC32K_ENABLE_Msk
                                                     | OSC32KCTRL_XOSC32K_XTALEN_Msk
                                                     | OSC32KCTRL_XOSC32K_EN32K_Msk
                                                     | OSC32KCTRL_XOSC32K_CGM_XT
                                                     | OSC32KCTRL_XOSC32K_STARTUP(0U));
    t = XOSC32K_TIMEOUT;
    while ((OSC32KCTRL_REGS->OSC32KCTRL_STATUS & OSC32KCTRL_STATUS_XOSC32KRDY_Msk) == 0U)
    {
        if (--t == 0U)
        {
            return CLOCK_NO_XOSC32K;    /* Stay on open-loop DFLL (still ~48 MHz) */
        }
    }

    /* 2. GCLK3 = XOSC32K, routed to the DFLL48M reference input. */
    GCLK_REGS->GCLK_GENCTRL[3] = GCLK_GENCTRL_SRC_XOSC32K | GCLK_GENCTRL_GENEN_Msk;
    while ((GCLK_REGS->GCLK_SYNCBUSY & GCLK_SYNCBUSY_GENCTRL_GCLK3) != 0U) { }

    GCLK_REGS->GCLK_PCHCTRL[OSCCTRL_GCLK_ID_DFLL48] = GCLK_PCHCTRL_GEN_GCLK3 | GCLK_PCHCTRL_CHEN_Msk;
    while ((GCLK_REGS->GCLK_PCHCTRL[OSCCTRL_GCLK_ID_DFLL48] & GCLK_PCHCTRL_CHEN_Msk) == 0U) { }

    /* 3. Park the CPU on OSCULP32K while the DFLL is reconfigured. */
    GCLK_REGS->GCLK_GENCTRL[0] = GCLK_GENCTRL_SRC_OSCULP32K | GCLK_GENCTRL_GENEN_Msk;
    while ((GCLK_REGS->GCLK_SYNCBUSY & GCLK_SYNCBUSY_GENCTRL_GCLK0) != 0U) { }

    /* 4. DFLL48M: disable, set multiplier, enable, keep factory trim,
     *    then switch to closed-loop mode. */
    OSCCTRL_REGS->OSCCTRL_DFLLCTRLA = 0U;
    while ((OSCCTRL_REGS->OSCCTRL_DFLLSYNC & OSCCTRL_DFLLSYNC_ENABLE_Msk) != 0U) { }

    OSCCTRL_REGS->OSCCTRL_DFLLMUL = OSCCTRL_DFLLMUL_MUL(DFLL_MUL)
                                  | OSCCTRL_DFLLMUL_FSTEP(1U)
                                  | OSCCTRL_DFLLMUL_CSTEP(1U);
    while ((OSCCTRL_REGS->OSCCTRL_DFLLSYNC & OSCCTRL_DFLLSYNC_DFLLMUL_Msk) != 0U) { }

    OSCCTRL_REGS->OSCCTRL_DFLLCTRLB = 0U;
    while ((OSCCTRL_REGS->OSCCTRL_DFLLSYNC & OSCCTRL_DFLLSYNC_DFLLCTRLB_Msk) != 0U) { }

    OSCCTRL_REGS->OSCCTRL_DFLLCTRLA = OSCCTRL_DFLLCTRLA_ENABLE_Msk;
    while ((OSCCTRL_REGS->OSCCTRL_DFLLSYNC & OSCCTRL_DFLLSYNC_ENABLE_Msk) != 0U) { }

    /* Re-write the factory coarse/fine values so the loop starts near 48 MHz */
    OSCCTRL_REGS->OSCCTRL_DFLLVAL = OSCCTRL_REGS->OSCCTRL_DFLLVAL;
    while ((OSCCTRL_REGS->OSCCTRL_DFLLSYNC & OSCCTRL_DFLLSYNC_DFLLVAL_Msk) != 0U) { }

    OSCCTRL_REGS->OSCCTRL_DFLLCTRLB = OSCCTRL_DFLLCTRLB_MODE_Msk;    /* closed loop */
    while ((OSCCTRL_REGS->OSCCTRL_DFLLSYNC & OSCCTRL_DFLLSYNC_DFLLCTRLB_Msk) != 0U) { }

    t = DFLL_RDY_TIMEOUT;
    while ((OSCCTRL_REGS->OSCCTRL_STATUS & OSCCTRL_STATUS_DFLLRDY_Msk) == 0U)
    {
        if (--t == 0U)
        {
            dfll_ready = false;
            break;
        }
    }

    /* 5. CPU back onto the DFLL. */
    GCLK_REGS->GCLK_GENCTRL[0] = GCLK_GENCTRL_SRC_DFLL | GCLK_GENCTRL_GENEN_Msk;
    while ((GCLK_REGS->GCLK_SYNCBUSY & GCLK_SYNCBUSY_GENCTRL_GCLK0) != 0U) { }

    if (!dfll_ready)
    {
        return CLOCK_NO_LOCK;
    }

    /* 6. Wait for fine lock against the crystal. */
    t = DFLL_LOCK_TIMEOUT;
    while (!clock_dfll_locked())
    {
        if (--t == 0U)
        {
            return CLOCK_NO_LOCK;
        }
    }

    return CLOCK_OK;
}

bool clock_dfll_locked(void)
{
    return (OSCCTRL_REGS->OSCCTRL_STATUS & OSCCTRL_STATUS_DFLLLCKF_Msk) != 0U;
}

/* ---------------------------------------------------------------------------
 * 1 ms SysTick timebase
 * ------------------------------------------------------------------------- */
void systick_init(void)
{
    (void)SysTick_Config(CPU_CLOCK_HZ / 1000UL);
}

uint32_t millis(void)
{
    return s_ms;    /* 32-bit aligned read is atomic on Cortex-M4 */
}

void SysTick_Handler(void)
{
    s_ms++;
}
