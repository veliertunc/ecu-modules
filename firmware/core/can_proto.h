/* CAN system-bus protocol (CANopen-style predefined connection set, 11-bit ids).
 *
 * CAN port 0 (CAN1) is the system bus between the MCM (master, node 127 by
 * default) and the slave modules. The same protocol runs on every open port.
 *
 *   Heartbeat  0x700 + node   1 byte: 0x05 operational, 0x7F safe state
 *   TPDO k     0x180 + 0x100*k + node  (k = 0..3): input image words 4k..4k+3, little endian
 *   RPDO k     0x200 + 0x100*k + node  (k = 0..3): output image words 4k..4k+3
 *              (a shorter frame writes only the words it carries)
 *   SDO        request 0x600 + node, response 0x580 + node, expedited transfers only
 *
 * SDO object dictionary (all values little endian):
 *   0x2000 + id  sub 0       parameter <id>, int32, read/write
 *   0x2F00       sub 0       command: write 0xA55A save, 0x5AA5 defaults, 0xDEAD reboot;
 *                            read 1 = unsaved changes
 *   0x2F01       sub n       device information word n (ecu_info_word), read only
 *   0x6000       sub n       input image word n, read only
 *   0x6200       sub n       output image word n, read/write
 *
 * Slave bus supervision: an RPDO or SDO request for this node, or a heartbeat
 * from node bus.master, resets the bus timeout (RULES.md 5.7).
 *
 * Per port: canN.enable, .bitrate, .heartbeat_ms, .tpdo_ms, .tpdo_count, .rpdo, .node.
 * Frames not consumed by the protocol are passed to can_proto_hook (CCM routing,
 * MCM process data). */
#ifndef CAN_PROTO_H
#define CAN_PROTO_H

#include <stdint.h>

#include "can_port.h"

/* SDO command specifiers and abort codes (CiA 301 subset) */
#define SDO_CCS_DOWNLOAD     0x20U   /* client -> server write, ccs 1 */
#define SDO_CCS_UPLOAD       0x40U   /* client -> server read, ccs 2 */
#define SDO_SCS_UPLOAD_4     0x43U   /* server: expedited upload, 4 bytes */
#define SDO_SCS_DOWNLOAD_OK  0x60U
#define SDO_ABORT            0x80U
#define SDO_AB_COMMAND       0x05040001UL
#define SDO_AB_READ_ONLY     0x06010002UL
#define SDO_AB_NO_OBJECT     0x06020000UL
#define SDO_AB_NO_SUB        0x06090011UL
#define SDO_AB_RANGE         0x06090030UL
#define SDO_AB_GENERAL       0x08000000UL
#define SDO_AB_STORE         0x08000020UL

#define SDO_IDX_PARAM        0x2000U
#define SDO_IDX_COMMAND      0x2F00U
#define SDO_IDX_INFO         0x2F01U
#define SDO_IDX_IN_IMAGE     0x6000U
#define SDO_IDX_OUT_IMAGE    0x6200U

void can_proto_start(void);
/* Board hook for every received frame not consumed by the protocol (weak default: none). */
void can_proto_hook(uint8_t port, const can_frame_t *f);
uint8_t can_proto_node(uint8_t port);

#endif
