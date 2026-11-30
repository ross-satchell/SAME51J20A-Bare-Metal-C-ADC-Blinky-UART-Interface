/**
 * @file adc.c
 * @brief Pot on PB04 (net A0) read by ADC1 / AIN6.
 *
 * Reference : VREFA (PA03). On this board PA03 is tied to +3V3 via J2.
 * Clock     : GCLK0 48 MHz / 16 = 3 MHz CLK_ADC
 * Sampling  : SAMPLEN = 63 -> 64 CLK_ADC = 21.3 us per sample. A 5k pot
 *             (worst-case ~1.25k Thevenin at mid-travel, 5k at the ends)
 *             settles to 12 bits in well under 1 us, so this is generous.
 * Averaging : 16 samples accumulated in hardware, ADJRES = 4 -> 12-bit
 *             average. Datasheet requires RESSEL = 16BIT when averaging.
 * One START = 16 conversions ~ 0.4 ms. main.c triggers one every 10 ms
 * (100 Hz) and collects the result on the next tick, so nothing blocks.
 */
#include "same51j20a.h"
#include "adc.h"

#define ADC     ADC1_REGS

static void adc_sync(void)
{
    while (ADC->ADC_SYNCBUSY != 0U) { }
}

void adc_init(void)
{
    uint32_t cal;

    /* Pins: PB04 -> ADC1 AIN6 (function B), PA03 -> VREFA (function B).
     * PB04 is even -> PMUXE of PMUX[2]; PA03 is odd -> PMUXO of PMUX[1]. */
    PORT_REGS->GROUP[1].PORT_PMUX[2] = (uint8_t)((PORT_REGS->GROUP[1].PORT_PMUX[2] & 0xF0U)
                                                 | PORT_PMUX_PMUXE(MUX_PB04B_ADC1_AIN6));
    PORT_REGS->GROUP[1].PORT_PINCFG[4] = PORT_PINCFG_PMUXEN_Msk;

    PORT_REGS->GROUP[0].PORT_PMUX[1] = (uint8_t)((PORT_REGS->GROUP[0].PORT_PMUX[1] & 0x0FU)
                                                 | PORT_PMUX_PMUXO(MUX_PA03B_ADC0_VREFA));
    PORT_REGS->GROUP[0].PORT_PINCFG[3] = PORT_PINCFG_PMUXEN_Msk;

    /* Clocks */
    MCLK_REGS->MCLK_APBDMASK |= MCLK_APBDMASK_ADC1_Msk;
    GCLK_REGS->GCLK_PCHCTRL[ADC1_GCLK_ID] = GCLK_PCHCTRL_GEN_GCLK0 | GCLK_PCHCTRL_CHEN_Msk;
    while ((GCLK_REGS->GCLK_PCHCTRL[ADC1_GCLK_ID] & GCLK_PCHCTRL_CHEN_Msk) == 0U) { }

    ADC->ADC_CTRLA = ADC_CTRLA_SWRST_Msk;
    while ((ADC->ADC_SYNCBUSY & ADC_SYNCBUSY_SWRST_Msk) != 0U) { }

    /* Factory bias calibration for ADC1 from the NVM software calibration
     * area. Without it, linearity is noticeably worse. */
    cal = SW0_FUSES_REGS->FUSES_SW0_WORD_0;
    ADC->ADC_CALIB = (uint16_t)(
          ADC_CALIB_BIASCOMP((cal & FUSES_SW0_WORD_0_ADC1_BIASCOMP_Msk) >> FUSES_SW0_WORD_0_ADC1_BIASCOMP_Pos)
        | ADC_CALIB_BIASR2R((cal & FUSES_SW0_WORD_0_ADC1_BIASR2R_Msk) >> FUSES_SW0_WORD_0_ADC1_BIASR2R_Pos)
        | ADC_CALIB_BIASREFBUF((cal & FUSES_SW0_WORD_0_ADC1_BIASREFBUF_Msk) >> FUSES_SW0_WORD_0_ADC1_BIASREFBUF_Pos));

    ADC->ADC_CTRLA    = ADC_CTRLA_PRESCALER_DIV16;
    adc_sync();
    ADC->ADC_REFCTRL  = ADC_REFCTRL_REFSEL_AREFA;
    adc_sync();
    ADC->ADC_INPUTCTRL = ADC_INPUTCTRL_MUXPOS_AIN6 | ADC_INPUTCTRL_MUXNEG_GND;
    adc_sync();
    ADC->ADC_CTRLB    = ADC_CTRLB_RESSEL_16BIT;
    adc_sync();
    ADC->ADC_AVGCTRL  = ADC_AVGCTRL_SAMPLENUM_16 | ADC_AVGCTRL_ADJRES(4U);
    adc_sync();
    ADC->ADC_SAMPCTRL = ADC_SAMPCTRL_SAMPLEN(63U);
    adc_sync();

    ADC->ADC_CTRLA |= ADC_CTRLA_ENABLE_Msk;
    adc_sync();

    /* The first conversion after enabling / changing the reference is not
     * valid. Run one and throw it away (one-off ~0.4 ms wait at boot only),
     * then start the first real conversion for main.c to collect. */
    adc_start();
    while ((ADC->ADC_INTFLAG & ADC_INTFLAG_RESRDY_Msk) == 0U) { }
    (void)ADC->ADC_RESULT;
    adc_start();
}

void adc_start(void)
{
    ADC->ADC_SWTRIG = ADC_SWTRIG_START_Msk;
}

/* Non-blocking: returns true and the 12-bit average if a result is ready. */
bool adc_read(uint16_t *result)
{
    if ((ADC->ADC_INTFLAG & ADC_INTFLAG_RESRDY_Msk) == 0U)
    {
        return false;
    }
    *result = ADC->ADC_RESULT;      /* reading RESULT clears RESRDY */
    return true;
}

uint32_t adc_to_mv(uint16_t raw)
{
    return ((uint32_t)raw * ADC_VREF_MV + (ADC_FULL_SCALE / 2U)) / ADC_FULL_SCALE;
}
