/**
 * @file adc.h
 * @brief ADC1 on PB04 (AIN6), VREFA on PA03, 16-sample hardware average.
 */
#ifndef ADC_H
#define ADC_H

#include <stdbool.h>
#include <stdint.h>

#define ADC_FULL_SCALE  4095U
#define ADC_VREF_MV     3300U   /* PA03/VREFA is tied to +3V3 through J2 (0R) */

void adc_init(void);
void adc_start(void);
bool adc_read(uint16_t *result);
uint32_t adc_to_mv(uint16_t raw);

#endif /* ADC_H */
