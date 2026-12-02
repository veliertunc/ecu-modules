/* Persistent, typed configuration parameters.
 *
 * Every parameter has a stable numeric id (never reuse or renumber an id),
 * a dotted name for the CLI, limits and a default. Values are int32.
 * Storage: flash, as (id, value) records with CRC (core/cfg_store.c), so a
 * firmware update keeps existing settings and new parameters get defaults.
 *
 * Access paths:
 *   CLI:    list | get <name> | set <name> <value> | save | defaults
 *   CAN:    SDO object 0x2000 + id, sub 0 (int32); command object 0x2F00:
 *           0xA55A save, 0x5AA5 load defaults, 0xDEAD reboot (core/can_proto.h)
 *   Modbus: (MCM service port) holding registers 0x1000 + 2*id (high word) and
 *           +1 (low word), command register 0x0F00 with the same command codes
 */
#ifndef PARAM_H
#define PARAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    PF_RW = 0,
    PF_REBOOT = 1 << 0,    /* takes effect after save + reboot */
    PF_RO = 1 << 1,
};

typedef struct {
    uint16_t id;
    const char *name;
    int32_t def, min, max;
    uint8_t flags;
    uint8_t can_port;      /* 1..3: only present if the board has this CAN port */
    const char *help;
} param_desc_t;

/* ---- common parameter ids (1..99). Board parameters use ids >= 100. */
enum {
    PID_NODE_ADDR = 1,     /* CAN node id 1..127; 0 = board default or DIP switch */
    PID_BUS_BAUD = 2,      /* Modbus RTU slave port (MCM service port only) */
    PID_BUS_PARITY = 3,    /* 0 none, 1 odd, 2 even */
    PID_BUS_STOP = 4,      /* 1 or 2 */
    PID_BUS_TIMEOUT = 5,   /* ms without master frame on the CAN system bus -> safe state; 0 off */
    PID_WATCHDOG = 6,      /* 1 = IWDG on */
    PID_CLI_BAUD = 7,
    PID_BUS_MASTER = 8,    /* CAN node id of the master (MCM) whose heartbeat counts as activity */
};
/* CAN port n (0..2): base 10 + 10*n */
#define PID_CAN_EN(n)      (10 + 10 * (n) + 0)
#define PID_CAN_BITRATE(n) (10 + 10 * (n) + 1)
#define PID_CAN_HB_MS(n)   (10 + 10 * (n) + 2)
#define PID_CAN_TPDO_MS(n) (10 + 10 * (n) + 3)
#define PID_CAN_TPDO_N(n)  (10 + 10 * (n) + 4)
#define PID_CAN_RPDO_EN(n) (10 + 10 * (n) + 5)
#define PID_CAN_NODE(n)    (10 + 10 * (n) + 6)

void param_init(void);                       /* defaults, then load from flash */
size_t param_count(void);
const param_desc_t *param_at(size_t i);
const param_desc_t *param_by_id(uint16_t id);
const param_desc_t *param_by_name(const char *name);
int32_t param_get(uint16_t id);
bool param_set(uint16_t id, int32_t value);  /* range-checked, RAM only */
void param_defaults(void);
bool param_save(void);
bool param_dirty(void);

#endif
