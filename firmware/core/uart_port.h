/* Interrupt-driven UART driver for USART1-3, UART4-5 and LPUART1.
 *
 * Modes:
 *   UART_MODE_PLAIN     RS-232 / debug console
 *   UART_MODE_RS485     half duplex, hardware DE pin (USARTx_DE alternate function)
 *   UART_MODE_RS422     full duplex, DE pin driven permanently high as GPIO
 * In RS-485 mode with echo suppression, bytes received while transmitting are
 * dropped (the bus transceivers keep their receiver enabled). */
#ifndef UART_PORT_H
#define UART_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "stm32g4xx_hal.h"

#define UART_RX_SIZE 512
#define UART_TX_SIZE 512

typedef enum { UART_MODE_PLAIN, UART_MODE_RS485, UART_MODE_RS422 } uart_mode_t;

typedef struct {
    UART_HandleTypeDef h;
    uart_mode_t mode;
    bool echo_suppress;
    uint8_t rx[UART_RX_SIZE];
    volatile uint16_t rx_head, rx_tail;
    uint8_t tx[UART_TX_SIZE];
    volatile uint16_t tx_pos, tx_len;
    volatile bool tx_busy;
    volatile uint32_t last_rx_us;
    volatile uint32_t rx_bytes, tx_bytes, errors, overruns;
    uint32_t baud;
    uint8_t parity, stop;
} uart_port_t;

bool uart_port_open(uart_port_t *p, const board_uart_t *hw, uart_mode_t mode, uint32_t baud, uint8_t parity,
                    uint8_t stop, bool echo_suppress);
size_t uart_port_read(uart_port_t *p, uint8_t *buf, size_t max);
size_t uart_port_available(const uart_port_t *p);
void uart_port_flush_rx(uart_port_t *p);
bool uart_port_write(uart_port_t *p, const uint8_t *data, size_t len);  /* false if busy/too long */
bool uart_port_busy(const uart_port_t *p);
uint32_t uart_port_char_us(const uart_port_t *p);  /* duration of one character */

#endif
