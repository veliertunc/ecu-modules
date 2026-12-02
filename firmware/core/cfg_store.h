/* Configuration storage in the last 4 KB of Flash (linker symbol __config_start).
 *
 * Layout: header { magic "ECUC", version, board_id, count, crc32 } followed by
 * count records { uint16 id, uint16 reserved, int32 value }. The CRC covers the
 * records. An invalid or foreign (other board_id) block reads as empty. */
#ifndef CFG_STORE_H
#define CFG_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t id;
    uint16_t reserved;
    int32_t value;
} cfg_record_t;

size_t cfg_store_count(uint16_t board_id);
bool cfg_store_record(size_t index, cfg_record_t *out);
bool cfg_store_write(uint16_t board_id, const cfg_record_t *recs, size_t n);

#endif
