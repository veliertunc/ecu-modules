/* MCM - Master Controller Module: CAN master on two system-bus segments
 * (CAN1 = segment 1, CAN2 = segment 2), field CAN3, RS-232 service port
 * (Modbus RTU slave for HMI/PC), CLI on the VCP. Default CAN node id 127.
 *
 * Process data is defined entirely by parameters:
 *   pollN.seg (0 off, 1 CAN1, 2 CAN2), .node, .mode (0 TPDO listen, 1 SDO read),
 *   .reg (first input word on the slave), .count, .period_ms, .img     N = 1..16
 *     mode 0: words come from the slave's TPDOs (words 0..15); period_ms = timeout
 *     mode 1: words are read by SDO 0x6000 sub reg.. every period_ms (any word)
 *   writeN.seg, .node, .reg (first output word on the slave, multiple of 4, <= 12),
 *   .count, .img (offset in the output image), .period_ms               N = 1..8
 *     sent as RPDOs 0x200 + 0x100*(reg/4) + node ...
 *
 * Input image (also sent as CAN TPDOs and readable on the service port):
 *   [0] poll entry OK bits (bit n = pollN+1 is current)
 *   [1] write entry OK bits   [2] CAN1 SDO timeouts   [3] CAN2 SDO timeouts
 *   [4] CAN1 errors   [5] CAN2 errors   [6] CAN1 nodes online   [7] CAN2 nodes online
 *   [8..127] data area: poll results at 8 + pollN.img
 * Output image: [0..63] values sent by the write entries (writeN.img). */
#include <stdlib.h>
#include <string.h>

#include "board_util.h"
#include "can_proto.h"
#include "ecu.h"
#include "platform.h"
#include "queue.h"
#include "semphr.h"

#define N_POLL 16
#define N_WRITE 8
#define DATA_OFF 8
#define IN_WORDS 128
#define OUT_WORDS 64
#define N_SEG 2
#define MAX_NODE 128

/* Ids 100-103 and 110-113 (RS-485 segment settings) are retired: never reuse. */
enum {
    PID_SDO_TIMEOUT = 120,
    PID_NODE_TIMEOUT = 121,
};
#define PID_POLL(n, f)  (200 + 8 * (n) + (f))
enum { PF_SEG, PF_NODE, PF_MODE, PF_REG, PF_COUNT, PF_PERIOD, PF_IMG };
#define PID_WR(n, f)    (400 + 8 * (n) + (f))
enum { WF_SEG, WF_NODE, WF_REG, WF_COUNT, WF_IMG, WF_PERIOD };

#define POLL_PARAMS(n, s)                                                                                \
    {PID_POLL(n, PF_SEG), s ".seg", 0, 0, 2, PF_RW, 0, "0 off, 1 CAN1, 2 CAN2"},                         \
    {PID_POLL(n, PF_NODE), s ".node", 1, 1, 127, PF_RW, 0, "slave CAN node id"},                         \
    {PID_POLL(n, PF_MODE), s ".mode", 0, 0, 1, PF_RW, 0, "0 TPDO (words 0-15), 1 SDO read"},              \
    {PID_POLL(n, PF_REG), s ".reg", 0, 0, 255, PF_RW, 0, "first input word on the slave"},                \
    {PID_POLL(n, PF_COUNT), s ".count", 4, 1, 16, PF_RW, 0, "words"},                                     \
    {PID_POLL(n, PF_PERIOD), s ".period_ms", 300, 10, 60000, PF_RW, 0, "TPDO: timeout, SDO: poll period"}, \
    {PID_POLL(n, PF_IMG), s ".img", 0, 0, IN_WORDS - DATA_OFF - 1, PF_RW, 0, "offset in input data area"}

#define WR_PARAMS(n, s)                                                                                   \
    {PID_WR(n, WF_SEG), s ".seg", 0, 0, 2, PF_RW, 0, "0 off, 1 CAN1, 2 CAN2"},                            \
    {PID_WR(n, WF_NODE), s ".node", 1, 1, 127, PF_RW, 0, "slave CAN node id"},                            \
    {PID_WR(n, WF_REG), s ".reg", 0, 0, 12, PF_RW, 0, "first output word on the slave, 0/4/8/12"},       \
    {PID_WR(n, WF_COUNT), s ".count", 1, 1, 16, PF_RW, 0, "words (reg + count <= 16)"},                    \
    {PID_WR(n, WF_IMG), s ".img", 0, 0, OUT_WORDS - 1, PF_RW, 0, "offset in output image"},                \
    {PID_WR(n, WF_PERIOD), s ".period_ms", 100, 10, 60000, PF_RW, 0, "RPDO period"}

static const param_desc_t s_params[] = {
    {PID_SDO_TIMEOUT, "bus.response_ms", 50, 5, 1000, PF_RW, 0, "SDO response timeout"},
    {PID_NODE_TIMEOUT, "bus.node_timeout_ms", 1000, 100, 60000, PF_RW, 0, "node offline after heartbeat silence"},
    POLL_PARAMS(0, "poll1"), POLL_PARAMS(1, "poll2"), POLL_PARAMS(2, "poll3"), POLL_PARAMS(3, "poll4"),
    POLL_PARAMS(4, "poll5"), POLL_PARAMS(5, "poll6"), POLL_PARAMS(6, "poll7"), POLL_PARAMS(7, "poll8"),
    POLL_PARAMS(8, "poll9"), POLL_PARAMS(9, "poll10"), POLL_PARAMS(10, "poll11"), POLL_PARAMS(11, "poll12"),
    POLL_PARAMS(12, "poll13"), POLL_PARAMS(13, "poll14"), POLL_PARAMS(14, "poll15"), POLL_PARAMS(15, "poll16"),
    WR_PARAMS(0, "write1"), WR_PARAMS(1, "write2"), WR_PARAMS(2, "write3"), WR_PARAMS(3, "write4"),
    WR_PARAMS(4, "write5"), WR_PARAMS(5, "write6"), WR_PARAMS(6, "write7"), WR_PARAMS(7, "write8"),
};

static volatile uint16_t s_in[IN_WORDS];
static volatile uint16_t s_out[OUT_WORDS];

const board_desc_t board = {
    .code = "MCM",
    .name = "Master Controller Module",
    .board_id = 1,
    .params = s_params,
    .param_count = ECU_ARRAY_SIZE(s_params),
    .in_img = s_in,
    .in_words = IN_WORDS,
    .out_img = s_out,
    .out_words = OUT_WORDS,
    .in_names = NULL,
    .out_names = NULL,
    .slave_port = {UART4, BPIN_AF(RS232_TX), BPIN_AF(RS232_RX), BPIN_NONE},   /* RS-232 service port */
    .slave_half_duplex = false,
    .default_node = 127,
    .cli_port = {LPUART1, BPIN_AF(VCP_TX), BPIN_AF(VCP_RX), BPIN_NONE},
    .can_count = 3,
    .can = {{FDCAN1, BPIN_AF(CAN1_TXD), BPIN_AF(CAN1_RXD)},
            {FDCAN2, BPIN_AF(CAN2_TXD), BPIN_AF(CAN2_RXD)},
            {FDCAN3, BPIN_AF(CAN3_TXD), BPIN_AF(CAN3_RXD)}},
    .led_run = BPIN(LED_RUN),
    .led_fault = BPIN(LED_FAULT),
    .dip = {BPIN(MODE0), BPIN(MODE1), BPIN(MODE2), BPIN(MODE3)},
    .safe_on_bus_timeout = false,
};

typedef struct {
    const char *name;
    uint8_t seg;                         /* 1 or 2; CAN port = seg - 1 */
    board_pin_t led;
    QueueHandle_t sdo_rsp;               /* SDO responses from the CAN task */
    SemaphoreHandle_t sdo_lock;          /* one SDO client transfer at a time (segment task, CLI) */
    volatile uint8_t sdo_node;           /* node of the pending SDO request, 0 = none */
    volatile uint32_t hb_ms[MAX_NODE];   /* last heartbeat per node, 0 = never */
    volatile uint8_t hb_state[MAX_NODE];
    uint32_t sdo_requests, sdo_timeouts, sdo_aborts;
} segment_t;

static segment_t s_seg[N_SEG] = {
    {.name = "seg1", .seg = 1, .led = BPIN(LED_BUS1)},
    {.name = "seg2", .seg = 2, .led = BPIN(LED_BUS2)},
};
static volatile uint32_t s_poll_ms[N_POLL];   /* last update of each poll entry, 0 = never */

static void set_ok_bit(volatile uint16_t *w, int n, bool ok)
{
    taskENTER_CRITICAL();
    if (ok) *w |= (uint16_t)(1U << n); else *w &= (uint16_t)~(1U << n);
    taskEXIT_CRITICAL();
}

static uint32_t stamp(void)
{
    uint32_t t = platform_millis();
    return t ? t : 1U;
}

/* ------------------------------------------------------------------ receive (CAN task context) */
static void rx_tpdo(segment_t *s, uint8_t node, uint32_t k, const can_frame_t *f)
{
    uint32_t first = 4U * k, words = f->len / 2U;
    for (int n = 0; n < N_POLL; n++) {
        if (param_get(PID_POLL(n, PF_SEG)) != s->seg || param_get(PID_POLL(n, PF_MODE)) != 0 ||
            param_get(PID_POLL(n, PF_NODE)) != node) {
            continue;
        }
        uint32_t reg = (uint32_t)param_get(PID_POLL(n, PF_REG));
        uint32_t cnt = (uint32_t)param_get(PID_POLL(n, PF_COUNT));
        uint32_t img = DATA_OFF + (uint32_t)param_get(PID_POLL(n, PF_IMG));
        bool hit = false;
        for (uint32_t w = 0; w < words; w++) {
            uint32_t sw = first + w;            /* slave input word */
            if (sw >= reg && sw < reg + cnt && img + (sw - reg) < IN_WORDS) {
                s_in[img + (sw - reg)] = (uint16_t)(f->data[2 * w] | (f->data[2 * w + 1] << 8));
                hit = true;
            }
        }
        if (hit) {
            s_poll_ms[n] = stamp();
        }
    }
}

void can_proto_hook(uint8_t port, const can_frame_t *f)
{
    if (port >= N_SEG || f->ext) {
        return;
    }
    segment_t *s = &s_seg[port];
    uint32_t fn = f->id & 0x780U;
    uint8_t node = (uint8_t)(f->id & 0x7FU);
    if (node == 0) {
        return;
    }
    if (fn == 0x700U && f->len >= 1) {
        s->hb_ms[node] = stamp();
        s->hb_state[node] = f->data[0];
    } else if (f->id >= 0x180U && f->id < 0x500U && (f->id & 0x7FU) && ((f->id - 0x180U) & 0x80U) == 0) {
        rx_tpdo(s, node, (f->id - 0x180U) >> 8, f);
    } else if (fn == 0x580U && node == s->sdo_node && f->len == 8) {
        xQueueOverwrite(s->sdo_rsp, f);
    }
}

/* ------------------------------------------------------------------ SDO client */
/* Returns 0 on success, -1 timeout, else the SDO abort code. */
static int32_t sdo_upload(segment_t *s, uint8_t node, uint16_t idx, uint8_t sub, uint32_t *v)
{
    can_port_t *c = ecu_can((uint8_t)(s->seg - 1));
    if (!c) {
        return -1;
    }
    can_frame_t q = {.id = 0x600U + node, .ext = false, .len = 8,
                     .data = {SDO_CCS_UPLOAD, (uint8_t)idx, (uint8_t)(idx >> 8), sub, 0, 0, 0, 0}};
    can_frame_t r;
    int32_t rc = -1;
    if (!xSemaphoreTake(s->sdo_lock, pdMS_TO_TICKS(1000))) {
        return -1;
    }
    xQueueReset(s->sdo_rsp);
    s->sdo_node = node;
    s->sdo_requests++;
    can_port_send(c, &q);
    TickType_t wait = pdMS_TO_TICKS((uint32_t)param_get(PID_SDO_TIMEOUT));
    TickType_t t0 = xTaskGetTickCount();
    for (;;) {
        TickType_t gone = xTaskGetTickCount() - t0;
        if (gone >= wait || !xQueueReceive(s->sdo_rsp, &r, wait - gone)) {
            s->sdo_timeouts++;
            break;
        }
        uint16_t ri = (uint16_t)(r.data[1] | (r.data[2] << 8));
        if (ri != idx || r.data[3] != sub) {
            continue;                    /* stale response */
        }
        uint32_t val = (uint32_t)r.data[4] | ((uint32_t)r.data[5] << 8) | ((uint32_t)r.data[6] << 16) |
                       ((uint32_t)r.data[7] << 24);
        if (r.data[0] == SDO_ABORT) {
            s->sdo_aborts++;
            rc = (int32_t)(val ? val : SDO_AB_GENERAL);
        } else {
            *v = val;
            rc = 0;
        }
        break;
    }
    s->sdo_node = 0;
    xSemaphoreGive(s->sdo_lock);
    return rc;
}

/* ------------------------------------------------------------------ segment task */
static bool send_write(segment_t *s, int n)
{
    can_port_t *c = ecu_can((uint8_t)(s->seg - 1));
    uint32_t reg = (uint32_t)param_get(PID_WR(n, WF_REG));
    uint32_t cnt = (uint32_t)param_get(PID_WR(n, WF_COUNT));
    uint32_t img = (uint32_t)param_get(PID_WR(n, WF_IMG));
    uint8_t node = (uint8_t)param_get(PID_WR(n, WF_NODE));
    if (!c || (reg & 3U) || reg + cnt > 16U || img + cnt > OUT_WORDS) {
        return false;                    /* RPDO k carries words 4k..4k+3 only */
    }
    bool ok = true;
    for (uint32_t w = 0; w < cnt; w += 4) {
        uint32_t k = (reg + w) / 4U;
        can_frame_t f = {.id = 0x200U + 0x100U * k + node, .ext = false, .len = 0};
        for (uint32_t i = w; i < cnt && i < w + 4; i++) {
            uint16_t v = s_out[img + i];
            f.data[f.len++] = (uint8_t)v;
            f.data[f.len++] = (uint8_t)(v >> 8);
        }
        ok &= can_port_send(c, &f);
    }
    return ok;
}

static uint16_t nodes_online(segment_t *s, uint32_t now)
{
    uint32_t tmo = (uint32_t)param_get(PID_NODE_TIMEOUT);
    uint16_t cnt = 0;
    for (int i = 1; i < MAX_NODE; i++) {
        uint32_t t = s->hb_ms[i];
        if (t && now - t <= tmo) {
            cnt++;
        }
    }
    return cnt;
}

static void segment_task(void *arg)
{
    segment_t *s = arg;
    uint8_t bit = ecu_register_task();
    uint32_t next_poll[N_POLL] = {0}, next_wr[N_WRITE] = {0};
    for (;;) {
        bool any = false, any_ok = false;
        uint32_t now = platform_millis();
        for (int n = 0; n < N_POLL; n++) {
            if (param_get(PID_POLL(n, PF_SEG)) != s->seg) {
                continue;
            }
            uint32_t period = (uint32_t)param_get(PID_POLL(n, PF_PERIOD));
            bool ok;
            if (param_get(PID_POLL(n, PF_MODE)) == 1) {
                if ((int32_t)(now - next_poll[n]) >= 0) {
                    next_poll[n] = now + period;
                    uint8_t node = (uint8_t)param_get(PID_POLL(n, PF_NODE));
                    uint32_t reg = (uint32_t)param_get(PID_POLL(n, PF_REG));
                    uint32_t cnt = (uint32_t)param_get(PID_POLL(n, PF_COUNT));
                    uint32_t img = DATA_OFF + (uint32_t)param_get(PID_POLL(n, PF_IMG));
                    bool all = true;
                    for (uint32_t i = 0; i < cnt && img + i < IN_WORDS && reg + i < 256U; i++) {
                        uint32_t v;
                        if (sdo_upload(s, node, SDO_IDX_IN_IMAGE, (uint8_t)(reg + i), &v) == 0) {
                            s_in[img + i] = (uint16_t)v;
                        } else {
                            all = false;
                            break;
                        }
                        ecu_task_alive(bit);
                    }
                    if (all) {
                        s_poll_ms[n] = stamp();
                    }
                }
                ok = s_poll_ms[n] && platform_millis() - s_poll_ms[n] <= 2U * period + 100U;
            } else {
                ok = s_poll_ms[n] && now - s_poll_ms[n] <= period;
            }
            set_ok_bit(&s_in[0], n, ok);
            any = true;
            any_ok |= ok;
        }
        for (int n = 0; n < N_WRITE; n++) {
            if (param_get(PID_WR(n, WF_SEG)) != s->seg || (int32_t)(now - next_wr[n]) < 0) {
                continue;
            }
            next_wr[n] = now + (uint32_t)param_get(PID_WR(n, WF_PERIOD));
            uint8_t node = (uint8_t)param_get(PID_WR(n, WF_NODE));
            uint32_t hb = s->hb_ms[node];
            bool sent = send_write(s, n);
            /* OK = frames queued and the node's heartbeat is current */
            set_ok_bit(&s_in[1], n, sent && hb && now - hb <= (uint32_t)param_get(PID_NODE_TIMEOUT));
        }
        can_port_t *c = ecu_can((uint8_t)(s->seg - 1));
        s_in[2 + s->seg - 1] = (uint16_t)s->sdo_timeouts;
        s_in[4 + s->seg - 1] = c ? (uint16_t)(c->tx_errors + c->bus_off + c->rx_overruns) : 0xFFFFU;
        s_in[6 + s->seg - 1] = nodes_online(s, now);
        bpin_write(&s->led, !(any && any_ok));        /* segment LED on (low) while process data is current */
        ecu_task_alive(bit);
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

void board_init(void)
{
    for (int i = 0; i < N_SEG; i++) {
        segment_t *s = &s_seg[i];
        platform_pin_out(s->led.port, s->led.pin, false, true);
        s->sdo_rsp = xQueueCreate(1, sizeof(can_frame_t));
        s->sdo_lock = xSemaphoreCreateMutex();
        if (s->sdo_rsp && s->sdo_lock) {
            xTaskCreate(segment_task, s->name, 384, s, ECU_PRIO_COMM, NULL);
        }
    }
    /* RS-232 service port handshake lines: RTS asserted, CTS not used by Modbus */
    platform_pin_out(PIN_RS232_RTS_PORT, PIN_RS232_RTS_PIN, false, false);
    platform_pin_in(PIN_RS232_CTS_PORT, PIN_RS232_CTS_PIN, GPIO_PULLDOWN);
}

void board_safe_state(bool on) { (void)on; }
void board_outputs_changed(void) {}
void board_param_changed(uint16_t id) { (void)id; }

uint16_t board_faults(void)
{
    /* fault if any enabled poll entry is failing */
    uint16_t enabled = 0;
    for (int n = 0; n < N_POLL; n++) {
        if (param_get(PID_POLL(n, PF_SEG))) {
            enabled |= (uint16_t)(1U << n);
        }
    }
    return (uint16_t)(enabled & ~s_in[0]);
}

static int32_t parse_int(const char *p)
{
    return (int32_t)strtol(p, NULL, 0);
}

bool board_cli(int argc, char **argv, void (*print)(const char *))
{
    if (argc == 1 && !strcmp(argv[0], "help")) {
        print("polls                 poll/write table state\r\n"
              "nodes                 nodes seen on CAN1/CAN2 (heartbeat)\r\n"
              "sdo <seg> <node> <index> <sub>   read a slave object (e.g. 0x2001 0)\r\n");
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "polls")) {
        for (int n = 0; n < N_POLL; n++) {
            if (param_get(PID_POLL(n, PF_SEG))) {
                ecu_printf(print, "poll%d can%ld node %ld %s word %ld x%ld -> in[%ld]  %s\r\n", n + 1,
                           (long)param_get(PID_POLL(n, PF_SEG)), (long)param_get(PID_POLL(n, PF_NODE)),
                           param_get(PID_POLL(n, PF_MODE)) ? "sdo" : "tpdo", (long)param_get(PID_POLL(n, PF_REG)),
                           (long)param_get(PID_POLL(n, PF_COUNT)), (long)(DATA_OFF + param_get(PID_POLL(n, PF_IMG))),
                           (s_in[0] >> n) & 1U ? "ok" : "FAIL");
            }
        }
        for (int n = 0; n < N_WRITE; n++) {
            if (param_get(PID_WR(n, WF_SEG))) {
                ecu_printf(print, "write%d can%ld node %ld out[%ld] x%ld -> word %ld  %s\r\n", n + 1,
                           (long)param_get(PID_WR(n, WF_SEG)), (long)param_get(PID_WR(n, WF_NODE)),
                           (long)param_get(PID_WR(n, WF_IMG)), (long)param_get(PID_WR(n, WF_COUNT)),
                           (long)param_get(PID_WR(n, WF_REG)), (s_in[1] >> n) & 1U ? "ok" : "FAIL");
            }
        }
        for (int i = 0; i < N_SEG; i++) {
            ecu_printf(print, "can%d sdo requests %lu timeouts %lu aborts %lu\r\n", i + 1,
                       (unsigned long)s_seg[i].sdo_requests, (unsigned long)s_seg[i].sdo_timeouts,
                       (unsigned long)s_seg[i].sdo_aborts);
        }
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "nodes")) {
        uint32_t now = platform_millis(), tmo = (uint32_t)param_get(PID_NODE_TIMEOUT);
        for (int i = 0; i < N_SEG; i++) {
            for (int n = 1; n < MAX_NODE; n++) {
                uint32_t t = s_seg[i].hb_ms[n];
                if (t) {
                    ecu_printf(print, "can%d node %3d  %s  %s  last %lu ms\r\n", i + 1, n,
                               now - t <= tmo ? "online " : "OFFLINE",
                               s_seg[i].hb_state[n] == 0x7F ? "safe" : "run ", (unsigned long)(now - t));
                }
            }
        }
        return true;
    }
    if (argc == 5 && !strcmp(argv[0], "sdo")) {
        int32_t seg = parse_int(argv[1]);
        if (seg < 1 || seg > N_SEG) {
            print("segment 1 or 2\r\n");
            return true;
        }
        uint32_t v = 0;
        int32_t r = sdo_upload(&s_seg[seg - 1], (uint8_t)parse_int(argv[2]), (uint16_t)parse_int(argv[3]),
                               (uint8_t)parse_int(argv[4]), &v);
        if (r == 0) {
            ecu_printf(print, "%ld (0x%08lx)\r\n", (long)(int32_t)v, (unsigned long)v);
        } else if (r == -1) {
            print("timeout\r\n");
        } else {
            ecu_printf(print, "abort 0x%08lx\r\n", (unsigned long)r);
        }
        return true;
    }
    return false;
}

void board_task(void *arg)
{
    (void)arg;
    uint8_t bit = ecu_register_task();
    for (;;) {
        ecu_task_alive(bit);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
