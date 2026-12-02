#include "can_proto.h"

#include <string.h>

#include "board.h"
#include "ecu.h"
#include "param.h"
#include "platform.h"
#include "task.h"

__attribute__((weak)) void can_proto_hook(uint8_t port, const can_frame_t *f)
{
    (void)port;
    (void)f;
}

uint8_t can_proto_node(uint8_t port)
{
    int32_t n = param_get(PID_CAN_NODE(port));
    if (n > 0) {
        return (uint8_t)n;
    }
    return ecu_node_address();      /* 1..127 */
}

static void tx_pdos(uint8_t port, can_port_t *c, uint8_t node)
{
    int32_t count = param_get(PID_CAN_TPDO_N(port));
    for (int32_t k = 0; k < count && (uint16_t)(4 * k) < board.in_words; k++) {
        can_frame_t f = {.id = 0x180U + 0x100U * (uint32_t)k + node, .ext = false, .len = 0};
        for (int w = 0; w < 4 && (uint16_t)(4 * k + w) < board.in_words; w++) {
            uint16_t v = board.in_img[4 * k + w];
            f.data[f.len++] = (uint8_t)v;
            f.data[f.len++] = (uint8_t)(v >> 8);
        }
        can_port_send(c, &f);
    }
}

static bool rx_pdo(uint8_t port, const can_frame_t *f, uint8_t node)
{
    if (f->ext || !param_get(PID_CAN_RPDO_EN(port))) {
        return false;
    }
    for (uint32_t k = 0; k < 4; k++) {
        if (f->id == 0x200U + 0x100U * k + node) {
            for (uint32_t w = 0; w < 4 && 2 * w + 1 < f->len; w++) {
                uint32_t idx = 4 * k + w;
                if (idx < board.out_words) {
                    board.out_img[idx] = (uint16_t)(f->data[2 * w] | (f->data[2 * w + 1] << 8));
                }
            }
            ecu_note_master_activity();
            board_outputs_changed();
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------------ SDO server */
static uint32_t sdo_read(uint16_t idx, uint8_t sub, uint32_t *v)
{
    if (idx >= SDO_IDX_PARAM && idx < SDO_IDX_COMMAND) {
        uint16_t id = (uint16_t)(idx - SDO_IDX_PARAM);
        if (!param_by_id(id)) return SDO_AB_NO_OBJECT;
        if (sub) return SDO_AB_NO_SUB;
        *v = (uint32_t)param_get(id);
        return 0;
    }
    switch (idx) {
    case SDO_IDX_COMMAND:
        if (sub) return SDO_AB_NO_SUB;
        *v = param_dirty() ? 1U : 0U;
        return 0;
    case SDO_IDX_INFO:
        if (sub >= ECU_INFO_WORDS) return SDO_AB_NO_SUB;
        *v = ecu_info_word(sub);
        return 0;
    case SDO_IDX_IN_IMAGE:
        if (sub >= board.in_words) return SDO_AB_NO_SUB;
        *v = board.in_img[sub];
        return 0;
    case SDO_IDX_OUT_IMAGE:
        if (sub >= board.out_words) return SDO_AB_NO_SUB;
        *v = board.out_img[sub];
        return 0;
    default:
        return SDO_AB_NO_OBJECT;
    }
}

static uint32_t sdo_write(uint16_t idx, uint8_t sub, uint32_t v)
{
    if (idx >= SDO_IDX_PARAM && idx < SDO_IDX_COMMAND) {
        uint16_t id = (uint16_t)(idx - SDO_IDX_PARAM);
        const param_desc_t *d = param_by_id(id);
        if (!d) return SDO_AB_NO_OBJECT;
        if (sub) return SDO_AB_NO_SUB;
        if (d->flags & PF_RO) return SDO_AB_READ_ONLY;
        if (!param_set(id, (int32_t)v)) return SDO_AB_RANGE;
        board_param_changed(id);
        return 0;
    }
    switch (idx) {
    case SDO_IDX_COMMAND: {
        if (sub) return SDO_AB_NO_SUB;
        int r = ecu_command((uint16_t)v);
        return r == 0 ? 0 : r == -1 ? SDO_AB_RANGE : SDO_AB_STORE;
    }
    case SDO_IDX_INFO:
    case SDO_IDX_IN_IMAGE:
        return SDO_AB_READ_ONLY;
    case SDO_IDX_OUT_IMAGE:
        if (sub >= board.out_words) return SDO_AB_NO_SUB;
        if (v > 0xFFFFU) return SDO_AB_RANGE;
        board.out_img[sub] = (uint16_t)v;
        board_outputs_changed();
        return 0;
    default:
        return SDO_AB_NO_OBJECT;
    }
}

static bool sdo_server(can_port_t *c, const can_frame_t *f, uint8_t node)
{
    if (f->ext || f->id != 0x600U + node) {
        return false;
    }
    can_frame_t r = {.id = 0x580U + node, .ext = false, .len = 8};
    uint16_t idx = (uint16_t)(f->data[1] | (f->data[2] << 8));
    uint8_t sub = f->data[3];
    uint32_t v = 0, abort = SDO_AB_COMMAND;
    uint8_t cmd = f->data[0];
    memcpy(&r.data[1], &f->data[1], 3);
    if (f->len == 8 && (cmd & 0xE0U) == SDO_CCS_UPLOAD) {
        abort = sdo_read(idx, sub, &v);
        r.data[0] = SDO_SCS_UPLOAD_4;
    } else if (f->len == 8 && (cmd & 0xE0U) == SDO_CCS_DOWNLOAD && (cmd & 0x02U)) {
        /* expedited download; size indicated (s = 1): 4 - n bytes are valid, zero-extended */
        uint8_t bytes = (cmd & 0x01U) ? (uint8_t)(4U - ((cmd >> 2) & 3U)) : 4U;
        for (uint8_t i = 0; i < bytes; i++) {
            v |= (uint32_t)f->data[4 + i] << (8 * i);
        }
        abort = sdo_write(idx, sub, v);
        r.data[0] = SDO_SCS_DOWNLOAD_OK;
        v = 0;
    }
    if (abort) {
        r.data[0] = SDO_ABORT;
        v = abort;
    }
    for (int i = 0; i < 4; i++) {
        r.data[4 + i] = (uint8_t)(v >> (8 * i));
    }
    ecu_note_master_activity();
    can_port_send(c, &r);
    return true;
}

/* ------------------------------------------------------------------ task */
static bool master_heartbeat(const can_frame_t *f)
{
    if (!f->ext && f->len >= 1 && f->id == 0x700U + (uint32_t)param_get(PID_BUS_MASTER)) {
        ecu_note_master_activity();
        return true;
    }
    return false;
}

static void can_task(void *arg)
{
    uint8_t port = (uint8_t)(uintptr_t)arg;
    can_port_t *c = ecu_can(port);
    uint8_t bit = ecu_register_task();
    uint8_t node = can_proto_node(port);
    uint32_t last_hb = 0, last_pdo = 0;
    for (;;) {
        can_frame_t f;
        while (can_port_recv(c, &f, pdMS_TO_TICKS(5))) {
            if (rx_pdo(port, &f, node) || sdo_server(c, &f, node)) {
                continue;
            }
            if (port == 0) {
                (void)master_heartbeat(&f);   /* still passed on: the MCM watches heartbeats */
            }
            can_proto_hook(port, &f);
        }
        uint32_t now = platform_millis();
        uint32_t hb = (uint32_t)param_get(PID_CAN_HB_MS(port));
        uint32_t pdo = (uint32_t)param_get(PID_CAN_TPDO_MS(port));
        if (hb && now - last_hb >= hb) {
            can_frame_t h = {.id = 0x700U + node, .ext = false, .len = 1};
            h.data[0] = ecu_in_safe_state() ? 0x7F : 0x05;
            can_port_send(c, &h);
            last_hb = now;
        }
        if (pdo && now - last_pdo >= pdo) {
            tx_pdos(port, c, node);
            last_pdo = now;
        }
        ecu_task_alive(bit);
    }
}

void can_proto_start(void)
{
    static const char *const names[] = {"can1", "can2", "can3"};
    for (uint8_t n = 0; n < board.can_count; n++) {
        if (ecu_can(n)) {
            xTaskCreate(can_task, names[n], 320, (void *)(uintptr_t)n, ECU_PRIO_COMM, NULL);
        }
    }
}
