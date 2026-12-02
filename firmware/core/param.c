#include "param.h"

#include <string.h>

#include "board.h"
#include "cfg_store.h"

#define PARAM_MAX 256

static const param_desc_t s_common[] = {
    {PID_NODE_ADDR, "node.addr", 0, 0, 127, PF_REBOOT, 0, "CAN node id, 0 = board default / DIP switch"},
    {PID_BUS_BAUD, "bus.baud", 115200, 1200, 1000000, PF_REBOOT, 0, "Modbus RTU service port baud rate (MCM)"},
    {PID_BUS_PARITY, "bus.parity", 2, 0, 2, PF_REBOOT, 0, "0 none, 1 odd, 2 even"},
    {PID_BUS_STOP, "bus.stop", 1, 1, 2, PF_REBOOT, 0, "stop bits"},
    {PID_BUS_TIMEOUT, "bus.timeout_ms", 500, 0, 60000, PF_RW, 0, "safe state after this CAN master silence, 0 = off"},
    {PID_BUS_MASTER, "bus.master", 127, 1, 127, PF_RW, 0, "master (MCM) CAN node id"},
    {PID_WATCHDOG, "wdg.enable", 1, 0, 1, PF_REBOOT, 0, "independent watchdog"},
    {PID_CLI_BAUD, "cli.baud", 115200, 9600, 1000000, PF_REBOOT, 0, "debug console baud rate"},
#define CAN_PARAMS(n, name)                                                                              \
    {PID_CAN_EN(n), name ".enable", 1, 0, 1, PF_REBOOT, (n) + 1, "port on"},                             \
    {PID_CAN_BITRATE(n), name ".bitrate", 500000, 20000, 1000000, PF_REBOOT, (n) + 1,                     \
     "20k/50k/100k/125k/250k/500k/1M"},                                                                   \
    {PID_CAN_HB_MS(n), name ".heartbeat_ms", 200, 0, 60000, PF_RW, (n) + 1, "heartbeat 0x700+node, 0 off"}, \
    {PID_CAN_TPDO_MS(n), name ".tpdo_ms", 100, 0, 60000, PF_RW, (n) + 1, "input image TPDO period, 0 off"},  \
    {PID_CAN_TPDO_N(n), name ".tpdo_count", 4, 0, 4, PF_RW, (n) + 1, "TPDOs sent (4 words each)"},         \
    {PID_CAN_RPDO_EN(n), name ".rpdo", 1, 0, 1, PF_RW, (n) + 1, "accept RPDOs into the output image"},       \
    {PID_CAN_NODE(n), name ".node", 0, 0, 127, PF_REBOOT, (n) + 1, "CAN node id, 0 = node.addr"}
    CAN_PARAMS(0, "can1"),
    CAN_PARAMS(1, "can2"),
    CAN_PARAMS(2, "can3"),
#undef CAN_PARAMS
};

static const param_desc_t *s_table[PARAM_MAX];
static int32_t s_value[PARAM_MAX];
static size_t s_count;
static bool s_dirty;

static void add(const param_desc_t *d)
{
    if (d->can_port && d->can_port > board.can_count) {
        return;
    }
    if (s_count < PARAM_MAX) {
        s_table[s_count++] = d;
    }
}

static int index_of(uint16_t id)
{
    for (size_t i = 0; i < s_count; i++) {
        if (s_table[i]->id == id) {
            return (int)i;
        }
    }
    return -1;
}

void param_defaults(void)
{
    for (size_t i = 0; i < s_count; i++) {
        s_value[i] = s_table[i]->def;
    }
    s_dirty = true;
}

void param_init(void)
{
    s_count = 0;
    for (size_t i = 0; i < sizeof(s_common) / sizeof(s_common[0]); i++) {
        add(&s_common[i]);
    }
    for (size_t i = 0; i < board.param_count; i++) {
        add(&board.params[i]);
    }
    param_defaults();
    s_dirty = false;

    cfg_record_t rec;
    size_t n = cfg_store_count(board.board_id);
    for (size_t k = 0; k < n; k++) {
        if (cfg_store_record(k, &rec)) {
            int i = index_of(rec.id);
            if (i >= 0 && rec.value >= s_table[i]->min && rec.value <= s_table[i]->max) {
                s_value[i] = rec.value;
            }
        }
    }
}

size_t param_count(void) { return s_count; }

const param_desc_t *param_at(size_t i) { return i < s_count ? s_table[i] : NULL; }

const param_desc_t *param_by_id(uint16_t id)
{
    int i = index_of(id);
    return i < 0 ? NULL : s_table[i];
}

const param_desc_t *param_by_name(const char *name)
{
    for (size_t i = 0; i < s_count; i++) {
        if (strcmp(s_table[i]->name, name) == 0) {
            return s_table[i];
        }
    }
    return NULL;
}

int32_t param_get(uint16_t id)
{
    int i = index_of(id);
    return i < 0 ? 0 : s_value[i];
}

bool param_set(uint16_t id, int32_t value)
{
    int i = index_of(id);
    if (i < 0 || (s_table[i]->flags & PF_RO) || value < s_table[i]->min || value > s_table[i]->max) {
        return false;
    }
    if (s_value[i] != value) {
        s_value[i] = value;
        s_dirty = true;
    }
    return true;
}

bool param_save(void)
{
    static cfg_record_t recs[PARAM_MAX];
    size_t n = 0;
    for (size_t i = 0; i < s_count; i++) {
        if (s_value[i] != s_table[i]->def) {      /* only non-default values are stored */
            recs[n].id = s_table[i]->id;
            recs[n].value = s_value[i];
            n++;
        }
    }
    bool ok = cfg_store_write(board.board_id, recs, n);
    if (ok) {
        s_dirty = false;
    }
    return ok;
}

bool param_dirty(void) { return s_dirty; }
