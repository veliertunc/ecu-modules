/* Helpers to build board_pin_t from the generated board_pins.h names. */
#ifndef BOARD_UTIL_H
#define BOARD_UTIL_H

#include "board.h"
#include "board_pins.h"

#define BPIN(net)    {PIN_##net##_PORT, PIN_##net##_PIN, 0}
#define BPIN_AF(net) {PIN_##net##_PORT, PIN_##net##_PIN, PIN_##net##_AF}
#define BPIN_NONE    {NULL, 0, 0}

static inline bool bpin_read(const board_pin_t *p)
{
    return HAL_GPIO_ReadPin(p->port, p->pin) == GPIO_PIN_SET;
}

static inline void bpin_write(const board_pin_t *p, bool v)
{
    HAL_GPIO_WritePin(p->port, p->pin, v ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

#endif
