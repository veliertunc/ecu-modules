/* FDCAN driver (classic CAN, L9616 transceiver: <= 1 Mbaud).
 *
 * Bit timing for the 170 MHz FDCAN kernel clock (PCLK1): 17 time quanta per bit,
 * TSEG1 = 13, TSEG2 = 3 (sample point 82.4 %), SJW = 3, prescaler = 10 MHz / bitrate-scaled:
 *   1 Mbit/s P=10, 500k P=20, 250k P=40, 125k P=80, 100k P=100, 50k P=200, 20k P=500.
 *
 * TX pin is configured open-drain: the L9616 TXO input needs 0.7 x VS (5 V) and
 * is pulled up by 2.2 kOhm on the board (DocID7425 Table 4, RULES.md 4.5). */
#ifndef CAN_PORT_H
#define CAN_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "board.h"
#include "queue.h"

typedef struct {
    uint32_t id;      /* 11-bit (std) or 29-bit (ext) */
    bool ext;
    uint8_t len;
    uint8_t data[8];
} can_frame_t;

typedef struct {
    FDCAN_HandleTypeDef h;
    QueueHandle_t rxq;
    uint32_t bitrate;
    volatile uint32_t rx_frames, tx_frames, rx_overruns, tx_errors, bus_off;
    bool up;
} can_port_t;

bool can_port_open(can_port_t *c, const board_can_t *hw, uint32_t bitrate);
bool can_port_send(can_port_t *c, const can_frame_t *f);
bool can_port_recv(can_port_t *c, can_frame_t *f, TickType_t wait);
uint32_t can_port_error_state(can_port_t *c);   /* FDCAN PSR register */

#endif
