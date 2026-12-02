#ifndef CRC_H
#define CRC_H

#include <stddef.h>
#include <stdint.h>

uint16_t crc16_modbus(const uint8_t *data, size_t len);   /* poly 0xA001, init 0xFFFF */
uint32_t crc32(const void *data, size_t len);             /* IEEE 802.3, reflected */

#endif
