/* Contract between the common core and one board (firmware/boards/<code>/board.c).
 *
 * Every board exposes the same data model:
 *   - an input image  (uint16 words the board produces: measurements, status)
 *   - an output image (uint16 words the board consumes: setpoints, commands)
 *   - a parameter table (persistent configuration, see core/param.h)
 * The core maps these onto Modbus registers, CAN PDOs and the CLI, so the
 * register map in docs/modbus_map.md applies to every interface. */
#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "param.h"
#include "stm32g4xx_hal.h"

#define BOARD_MAX_CAN 3

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    uint8_t af;
} board_pin_t;

typedef struct {
    USART_TypeDef *uart;    /* NULL: not present */
    board_pin_t tx, rx, de; /* de.port NULL: no driver-enable pin */
} board_uart_t;

typedef struct {
    FDCAN_GlobalTypeDef *fdcan;
    board_pin_t tx, rx;
} board_can_t;

typedef struct {
    const char *code;                 /* "IOM" */
    const char *name;                 /* "IO Module" */
    uint16_t board_id;                /* 1 MCM, 2 CCM, 3 ACM, 4 DCM, 5 IOM */

    const param_desc_t *params;       /* board-specific parameters (ids >= 100) */
    size_t param_count;

    volatile uint16_t *in_img;
    uint16_t in_words;
    volatile uint16_t *out_img;
    uint16_t out_words;
    const char *const *in_names;      /* for CLI "status", may be NULL */
    const char *const *out_names;

    board_uart_t slave_port;          /* Modbus RTU slave: system bus (or MCM service port) */
    bool slave_half_duplex;           /* suppress own echo (RS-485 with /RE tied low) */
    board_uart_t cli_port;            /* VCP on STDC14, uart NULL if not routed */

    uint8_t can_count;
    board_can_t can[BOARD_MAX_CAN];

    board_pin_t led_run, led_fault;   /* active low */
    board_pin_t dip[4];               /* address/mode switch to GND, pull-up */

    bool safe_on_bus_timeout;         /* slaves: true; master: false */
} board_desc_t;

extern const board_desc_t board;

/* Called once after parameters are loaded, before the scheduler starts. */
void board_init(void);
/* Board application task (created by the core). */
void board_task(void *arg);
/* Enter (true) or leave (false) the safe state: outputs off / 0 V / 4 mA. */
void board_safe_state(bool on);
/* Called after the output image was written through Modbus/CAN/CLI. */
void board_outputs_changed(void);
/* Called after a parameter changed at run time (apply if possible). */
void board_param_changed(uint16_t id);
/* Optional extra CLI command; return false if unknown. */
bool board_cli(int argc, char **argv, void (*print)(const char *));
/* Fault summary bit mask for the FAULT LED (0 = no fault). */
uint16_t board_faults(void);

#endif
