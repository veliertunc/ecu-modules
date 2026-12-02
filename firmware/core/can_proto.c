#include "can_proto.h"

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
    return (uint8_t)(ecu_node_address() & 0x7FU);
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
            if (!rx_pdo(port, &f, node)) {
                can_proto_hook(port, &f);
            }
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
