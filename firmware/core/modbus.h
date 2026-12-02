/* Modbus RTU: common register map, slave and master (MCM RS-232 service port).
 * The system bus is CAN (core/can_proto.h); Modbus mirrors the same data model.
 *
 * Register map (identical on every board, see docs/bus_map.md):
 *   Discrete inputs  (FC02)        bit n  = input image word 0, bit n
 *   Coils            (FC01/05/15)  bit n  = output image word 0, bit n
 *   Input registers  (FC04)  0x0000+    input image
 *                            0x0F00+    device info (board id, version, node, uptime, faults)
 *   Holding registers(FC03/06/16) 0x0000+ output image
 *                            0x0F00     command: 0xA55A save params, 0x5AA5 defaults, 0xDEAD reboot
 *                            0x1000+2*id parameter <id> high word, +1 low word (write high first)
 */
#ifndef MODBUS_H
#define MODBUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "uart_port.h"

#define MB_FRAME_MAX 256

#define MB_REG_INFO     0x0F00
#define MB_REG_COMMAND  0x0F00
#define MB_REG_PARAM    0x1000

enum { MB_EX_NONE = 0, MB_EX_FUNC = 1, MB_EX_ADDR = 2, MB_EX_VALUE = 3, MB_EX_FAIL = 4 };

/* Process one request PDU (function code + data). Returns response PDU length. */
size_t mb_process_pdu(const uint8_t *req, size_t len, uint8_t *rsp);

/* ---- slave */
typedef struct {
    uart_port_t *port;
    uint8_t addr;
    uint8_t frame[MB_FRAME_MAX];
    size_t len;
    uint32_t gap_us;
    volatile uint32_t last_valid_ms;   /* last frame addressed to us */
    uint32_t frames, crc_errors, exceptions;
} mb_slave_t;

void mb_slave_init(mb_slave_t *s, uart_port_t *port, uint8_t addr);
void mb_slave_poll(mb_slave_t *s);     /* call every ~1 ms */

/* ---- master (MCM) */
typedef struct {
    uart_port_t *port;
    uint32_t timeout_ms;
    uint32_t gap_us;
    uint32_t requests, timeouts, errors;
    uint8_t tx[MB_FRAME_MAX];
    uint8_t rx[MB_FRAME_MAX];
} mb_master_t;

void mb_master_init(mb_master_t *m, uart_port_t *port, uint32_t timeout_ms);
/* fc 3 or 4. Returns 0 on success, Modbus exception code, or -1 timeout / -2 CRC. */
int mb_master_read(mb_master_t *m, uint8_t node, uint8_t fc, uint16_t reg, uint16_t count, uint16_t *out);
int mb_master_write(mb_master_t *m, uint8_t node, uint16_t reg, uint16_t count, const uint16_t *val);

#endif
