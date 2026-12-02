#include "cfg_store.h"

#include <string.h>

#include "crc.h"
#include "stm32g4xx_hal.h"

#define CFG_MAGIC   0x43554345UL   /* "ECUC" little endian */
#define CFG_VERSION 1U

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t board_id;
    uint32_t count;
    uint32_t crc;
} cfg_header_t;

extern const uint8_t __config_start[];
extern const uint8_t __config_size[];

static const cfg_header_t *hdr(void) { return (const cfg_header_t *)__config_start; }
static const cfg_record_t *recs(void) { return (const cfg_record_t *)(__config_start + sizeof(cfg_header_t)); }
static size_t region_size(void) { return (size_t)__config_size; }

static size_t max_records(void) { return (region_size() - sizeof(cfg_header_t)) / sizeof(cfg_record_t); }

size_t cfg_store_count(uint16_t board_id)
{
    const cfg_header_t *h = hdr();
    if (h->magic != CFG_MAGIC || h->version != CFG_VERSION || h->board_id != board_id ||
        h->count > max_records()) {
        return 0;
    }
    if (crc32(recs(), h->count * sizeof(cfg_record_t)) != h->crc) {
        return 0;
    }
    return h->count;
}

bool cfg_store_record(size_t index, cfg_record_t *out)
{
    memcpy(out, &recs()[index], sizeof(*out));
    return true;
}

/* STM32G474: in dual-bank mode (OPTR.DBANK = 1) pages are 2 KB and the region
 * spans bank 2 pages 126..127; in single-bank mode pages are 4 KB and the region
 * is page 127 (RM0440 section 3.3.1). */
static bool erase_region(void)
{
    FLASH_EraseInitTypeDef e = {0};
    uint32_t err = 0;
    uint32_t addr = (uint32_t)__config_start;
    e.TypeErase = FLASH_TYPEERASE_PAGES;
    if (READ_BIT(FLASH->OPTR, FLASH_OPTR_DBANK)) {
        uint32_t bank_size = FLASH_SIZE / 2U;
        e.Banks = (addr - FLASH_BASE) >= bank_size ? FLASH_BANK_2 : FLASH_BANK_1;
        e.Page = ((addr - FLASH_BASE) % bank_size) / 2048U;
        e.NbPages = region_size() / 2048U;
    } else {
        e.Banks = FLASH_BANK_1;
        e.Page = (addr - FLASH_BASE) / 4096U;
        e.NbPages = region_size() / 4096U;
    }
    return HAL_FLASHEx_Erase(&e, &err) == HAL_OK;
}

bool cfg_store_write(uint16_t board_id, const cfg_record_t *r, size_t n)
{
    static uint8_t image[4096] __attribute__((aligned(8)));
    if (n > max_records() || sizeof(image) < region_size()) {
        return false;
    }
    memset(image, 0xFF, sizeof(image));
    cfg_header_t h = {CFG_MAGIC, CFG_VERSION, board_id, (uint32_t)n, crc32(r, n * sizeof(cfg_record_t))};
    memcpy(image, &h, sizeof(h));
    memcpy(image + sizeof(h), r, n * sizeof(cfg_record_t));
    size_t len = (sizeof(h) + n * sizeof(cfg_record_t) + 7U) & ~7U;

    bool ok;
    HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
    ok = erase_region();
    for (size_t off = 0; ok && off < len; off += 8) {
        uint64_t dw;
        memcpy(&dw, image + off, 8);
        ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, (uint32_t)__config_start + off, dw) == HAL_OK;
    }
    HAL_FLASH_Lock();
    return ok && cfg_store_count(board_id) == n;
}
