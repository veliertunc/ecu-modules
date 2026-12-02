/* Platform layer: clocks, time base, fault handling. */
#ifndef PLATFORM_H
#define PLATFORM_H

#include <stdbool.h>
#include <stdint.h>
#include "stm32g4xx_hal.h"

/* 24 MHz HSE (AN5093 Fig. 8) -> PLL -> 170 MHz SYSCLK, boost mode, 4 wait states. */
#define PLATFORM_SYSCLK_HZ 170000000UL

void platform_init(void);           /* HAL_Init + clocks + DWT */
uint32_t platform_micros(void);     /* free running microsecond counter (DWT, wraps) */
uint32_t platform_millis(void);     /* HAL tick */
void platform_reboot(void);
const char *platform_reset_cause(void);
void platform_uid(uint32_t uid[3]);
void platform_gpio_clock(GPIO_TypeDef *port);

/* Configure one pin. af < 0: plain GPIO. */
void platform_pin_af(GPIO_TypeDef *port, uint16_t pin, uint8_t af, uint32_t mode, uint32_t pull);
void platform_pin_out(GPIO_TypeDef *port, uint16_t pin, bool open_drain, bool level);
void platform_pin_in(GPIO_TypeDef *port, uint16_t pin, uint32_t pull);
void platform_pin_analog(GPIO_TypeDef *port, uint16_t pin);

void ecu_fatal(const char *why);

#endif
