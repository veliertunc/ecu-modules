/* CAN process-image protocol (CANopen-style predefined connection set, 11-bit ids).
 *
 *   Heartbeat  0x700 + node   1 byte: 0x05 operational, 0x7F safe state
 *   TPDO k     0x180 + 0x100*k + node  (k = 0..3): input image words 4k..4k+3, little endian
 *   RPDO k     0x200 + 0x100*k + node  (k = 0..3): output image words 4k..4k+3
 *
 * Per port: canN.enable, .bitrate, .heartbeat_ms, .tpdo_ms, .tpdo_count, .rpdo, .node.
 * Frames that are not RPDOs for this node are passed to can_proto_hook (CCM routing,
 * MCM image exchange). */
#ifndef CAN_PROTO_H
#define CAN_PROTO_H

#include <stdint.h>

#include "can_port.h"

void can_proto_start(void);
/* Board hook for every received frame not consumed as an RPDO (weak default: none). */
void can_proto_hook(uint8_t port, const can_frame_t *f);
uint8_t can_proto_node(uint8_t port);

#endif
