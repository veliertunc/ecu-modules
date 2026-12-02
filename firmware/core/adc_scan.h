/* Continuous ADC1 scan with circular DMA and 16x hardware oversampling
 * (12-bit result, averaged). Results land in a caller buffer, one word per
 * channel, always the latest value. Used by ACM (analog inputs) and DCM
 * (H-bridge current sense). */
#ifndef ADC_SCAN_H
#define ADC_SCAN_H

#include <stdbool.h>
#include <stdint.h>

#define ADC_SCAN_MAX 16

bool adc_scan_start(const uint32_t *channels, uint8_t count, volatile uint16_t *results);

#endif
