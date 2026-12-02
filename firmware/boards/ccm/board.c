/* CCM - Communication Module: configurable gateway between 2x RS-232, 2x RS-485/422
 * and 3x CAN. CAN1 is also the system bus: configuration (SDO) and statistics
 * (TPDO) go over it like on every module; the VCP (LPUART1) carries the CLI.
 * Routes that use CAN1 share the bus with the system traffic: keep their ids
 * clear of the CANopen-style ids 0x080-0x7FF used by the modules (use extended ids).
 *
 * Ports: 1 RS232_1, 2 RS232_2, 3 P1 (RS-485/422), 4 P2 (RS-485/422), 5 CAN1, 6 CAN2, 7 CAN3.
 *
 * Routes (route1..route8): src -> dst.
 *   serial -> serial  bytes forwarded unchanged
 *   serial -> CAN     bytes packed into frames (up to 8) with id routeN.can_id
 *   CAN    -> serial  payload of frames matching (id & mask) == filter written to the port
 *   CAN    -> CAN     matching frames forwarded unchanged
 *
 * Input image: [0] port up flags (bit p-1), [1..8] RS232_1..P2 rx/tx byte counters,
 * [9..14] CAN1..3 rx/tx frame counters, [15] UART errors, [16] frames/bytes dropped.
 * Output image: [0] reserved. */
#include <string.h>

#include "board_util.h"
#include "can_proto.h"
#include "ecu.h"
#include "platform.h"
#include "queue.h"

#define N_SER 4
#define N_ROUTE 8
#define PORT_CAN1 5

#define PID_SER(p, f)  (100 + 10 * (p) + (f))   /* p 0..3 */
enum { SF_BAUD, SF_PARITY, SF_STOP, SF_MODE, SF_SLR, SF_ENABLE, SF_FLOW };
#define PID_RT(r, f)   (200 + 10 * (r) + (f))   /* r 0..7 */
enum { RF_SRC, RF_DST, RF_CAN_ID, RF_CAN_EXT, RF_FILTER, RF_MASK };

#define SER_PARAMS(p, s, mode_max, mode_help)                                                            \
    {PID_SER(p, SF_ENABLE), s ".enable", 1, 0, 1, PF_REBOOT, 0, "port on"},                              \
    {PID_SER(p, SF_BAUD), s ".baud", 115200, 300, 1000000, PF_REBOOT, 0, "baud rate"},                    \
    {PID_SER(p, SF_PARITY), s ".parity", 0, 0, 2, PF_REBOOT, 0, "0 none, 1 odd, 2 even"},                 \
    {PID_SER(p, SF_STOP), s ".stop", 1, 1, 2, PF_REBOOT, 0, "stop bits"},                                 \
    {PID_SER(p, SF_MODE), s ".mode", 0, 0, mode_max, PF_REBOOT, 0, mode_help}

#define RT_PARAMS(r, s)                                                                                   \
    {PID_RT(r, RF_SRC), s ".src", 0, 0, 7, PF_RW, 0, "0 off, 1-2 RS232, 3-4 P1/P2, 5-7 CAN1-3"},         \
    {PID_RT(r, RF_DST), s ".dst", 0, 0, 7, PF_RW, 0, "destination port"},                                \
    {PID_RT(r, RF_CAN_ID), s ".can_id", 0x100, 0, 0x1FFFFFFF, PF_RW, 0, "id for serial->CAN frames"},    \
    {PID_RT(r, RF_CAN_EXT), s ".can_ext", 0, 0, 1, PF_RW, 0, "1 = 29-bit id"},                           \
    {PID_RT(r, RF_FILTER), s ".filter", 0, 0, 0x1FFFFFFF, PF_RW, 0, "CAN source: (id & mask) == filter"}, \
    {PID_RT(r, RF_MASK), s ".mask", 0, 0, 0x1FFFFFFF, PF_RW, 0, "CAN source id mask, 0 = all"}

static const param_desc_t s_params[] = {
    SER_PARAMS(0, "rs232_1", 0, "always RS-232"),
    {PID_SER(0, SF_FLOW), "rs232_1.flow", 0, 0, 1, PF_RW, 0, "1 = RTS/CTS handshake"},
    SER_PARAMS(1, "rs232_2", 0, "always RS-232"),
    {PID_SER(1, SF_FLOW), "rs232_2.flow", 0, 0, 1, PF_RW, 0, "1 = RTS/CTS handshake"},
    SER_PARAMS(2, "p1", 1, "0 RS-485 2-wire (fit LINK jumpers), 1 RS-422 4-wire"),
    {PID_SER(2, SF_SLR), "p1.slow", 0, 0, 1, PF_RW, 0, "1 = 250 kbps slew limit (STR485 SLR)"},
    SER_PARAMS(3, "p2", 1, "0 RS-485 2-wire (fit LINK jumpers), 1 RS-422 4-wire"),
    {PID_SER(3, SF_SLR), "p2.slow", 0, 0, 1, PF_RW, 0, "1 = 250 kbps slew limit (STR485 SLR)"},
    RT_PARAMS(0, "route1"), RT_PARAMS(1, "route2"), RT_PARAMS(2, "route3"), RT_PARAMS(3, "route4"),
    RT_PARAMS(4, "route5"), RT_PARAMS(5, "route6"), RT_PARAMS(6, "route7"), RT_PARAMS(7, "route8"),
};

#define IN_WORDS 17
#define OUT_WORDS 1
static volatile uint16_t s_in[IN_WORDS];
static volatile uint16_t s_out[OUT_WORDS];
static const char *const s_in_names[IN_WORDS] = {
    "ports_up", "rs232_1_rx", "rs232_1_tx", "rs232_2_rx", "rs232_2_tx", "p1_rx", "p1_tx", "p2_rx", "p2_tx",
    "can1_rx", "can1_tx", "can2_rx", "can2_tx", "can3_rx", "can3_tx", "uart_err", "dropped"};
static const char *const s_out_names[OUT_WORDS] = {"reserved"};

const board_desc_t board = {
    .code = "CCM",
    .name = "Communication Module",
    .board_id = 2,
    .params = s_params,
    .param_count = ECU_ARRAY_SIZE(s_params),
    .in_img = s_in,
    .in_words = IN_WORDS,
    .out_img = s_out,
    .out_words = OUT_WORDS,
    .in_names = s_in_names,
    .out_names = s_out_names,
    .slave_port = {NULL, BPIN_NONE, BPIN_NONE, BPIN_NONE},   /* system bus is CAN1 */
    .slave_half_duplex = false,
    .cli_port = {LPUART1, BPIN_AF(VCP_TX), BPIN_AF(VCP_RX), BPIN_NONE},
    .can_count = 3,
    .can = {{FDCAN1, BPIN_AF(CAN1_TXD), BPIN_AF(CAN1_RXD)},
            {FDCAN2, BPIN_AF(CAN2_TXD), BPIN_AF(CAN2_RXD)},
            {FDCAN3, BPIN_AF(CAN3_TXD), BPIN_AF(CAN3_RXD)}},
    .led_run = BPIN(LED_RUN),
    .led_fault = BPIN(LED_FAULT),
    .dip = {BPIN(ADDR0), BPIN(ADDR1), BPIN(ADDR2), BPIN(ADDR3)},
    .safe_on_bus_timeout = false,    /* a gateway has no outputs to make safe */
};

static const board_uart_t s_ser_hw[N_SER] = {
    {USART1, BPIN_AF(RS232_1_TX), BPIN_AF(RS232_1_RX), BPIN_NONE},
    {UART4, BPIN_AF(RS232_2_TX), BPIN_AF(RS232_2_RX), BPIN_NONE},
    {USART2, BPIN_AF(P1_TX), BPIN_AF(P1_RX), BPIN_AF(P1_DE)},
    {USART3, BPIN_AF(P2_TX), BPIN_AF(P2_RX), BPIN_AF(P2_DE)},
};
static const board_pin_t s_rts[2] = {BPIN(RS232_1_RTS), BPIN(RS232_2_RTS)};
static const board_pin_t s_cts1 = BPIN(RS232_1_CTS);
static const board_pin_t s_slr[2] = {BPIN(P1_SLR), BPIN(P2_SLR)};

#define TXQ_SIZE 1024
typedef struct {
    uint8_t buf[TXQ_SIZE];
    uint16_t head, tail;
} txq_t;

static uart_port_t s_ser[N_SER];
static bool s_ser_up[N_SER];
static txq_t s_txq[N_SER];
static QueueHandle_t s_canq;
static uint16_t s_dropped;

typedef struct {
    uint8_t port;
    can_frame_t f;
} can_msg_t;

/* ------------------------------------------------------------------ helpers */
static void txq_put(int p, const uint8_t *d, size_t n)
{
    txq_t *q = &s_txq[p];
    for (size_t i = 0; i < n; i++) {
        uint16_t next = (uint16_t)((q->head + 1U) % TXQ_SIZE);
        if (next == q->tail) {
            s_dropped++;
            return;
        }
        q->buf[q->head] = d[i];
        q->head = next;
    }
}

static bool cts_ok(int p)
{
    if (p > 1 || !param_get(PID_SER(p, SF_FLOW))) {
        return true;
    }
    /* RS232_1 CTS is wired to PC3; RS232_2 CTS is on PB7 (UART4_CTS AF, read as GPIO level).
     * ST3232 inverts: TTL low = CTS asserted. */
    if (p == 0) {
        return !bpin_read(&s_cts1);
    }
    return HAL_GPIO_ReadPin(PIN_RS232_2_CTS_PORT, PIN_RS232_2_CTS_PIN) == GPIO_PIN_RESET;
}

static void txq_drain(int p)
{
    txq_t *q = &s_txq[p];
    if (!s_ser_up[p] || q->head == q->tail || uart_port_busy(&s_ser[p]) || !cts_ok(p)) {
        return;
    }
    uint8_t chunk[128];
    size_t n = 0;
    while (q->tail != q->head && n < sizeof(chunk)) {
        chunk[n++] = q->buf[q->tail];
        q->tail = (uint16_t)((q->tail + 1U) % TXQ_SIZE);
    }
    uart_port_write(&s_ser[p], chunk, n);
}

static void deliver_bytes(int r, uint8_t dst, const uint8_t *d, size_t n)
{
    if (dst >= 1 && dst <= N_SER) {
        txq_put(dst - 1, d, n);
    } else if (dst >= PORT_CAN1 && dst < PORT_CAN1 + 3) {
        can_port_t *c = ecu_can((uint8_t)(dst - PORT_CAN1));
        if (!c) {
            return;
        }
        for (size_t off = 0; off < n; off += 8) {
            can_frame_t f = {.id = (uint32_t)param_get(PID_RT(r, RF_CAN_ID)),
                             .ext = param_get(PID_RT(r, RF_CAN_EXT)) != 0,
                             .len = (uint8_t)(n - off > 8 ? 8 : n - off)};
            memcpy(f.data, d + off, f.len);
            if (!can_port_send(c, &f)) {
                s_dropped++;
            }
        }
    }
}

static bool can_match(int r, const can_frame_t *f)
{
    uint32_t mask = (uint32_t)param_get(PID_RT(r, RF_MASK));
    return (f->id & mask) == ((uint32_t)param_get(PID_RT(r, RF_FILTER)) & mask);
}

/* Called from the CAN tasks: hand over to the gateway task. */
void can_proto_hook(uint8_t port, const can_frame_t *f)
{
    can_msg_t m = {port, *f};
    if (s_canq && xQueueSend(s_canq, &m, 0) != pdTRUE) {
        s_dropped++;
    }
}

/* ------------------------------------------------------------------ board API */
void board_init(void)
{
    for (int p = 0; p < N_SER; p++) {
        if (!param_get(PID_SER(p, SF_ENABLE))) {
            continue;
        }
        uart_mode_t mode = UART_MODE_PLAIN;
        if (p >= 2) {
            mode = param_get(PID_SER(p, SF_MODE)) ? UART_MODE_RS422 : UART_MODE_RS485;
        }
        s_ser_up[p] = uart_port_open(&s_ser[p], &s_ser_hw[p], mode, (uint32_t)param_get(PID_SER(p, SF_BAUD)),
                                     (uint8_t)param_get(PID_SER(p, SF_PARITY)),
                                     (uint8_t)param_get(PID_SER(p, SF_STOP)), true);
    }
    for (int i = 0; i < 2; i++) {
        platform_pin_out(s_rts[i].port, s_rts[i].pin, false, false);   /* RTS asserted (TTL low) */
        platform_pin_out(s_slr[i].port, s_slr[i].pin, false, param_get(PID_SER(2 + i, SF_SLR)) != 0);
    }
    platform_pin_in(s_cts1.port, s_cts1.pin, GPIO_PULLDOWN);
    platform_pin_in(PIN_RS232_2_CTS_PORT, PIN_RS232_2_CTS_PIN, GPIO_PULLDOWN);
    s_canq = xQueueCreate(32, sizeof(can_msg_t));
}

void board_safe_state(bool on) { (void)on; }
void board_outputs_changed(void) {}

void board_param_changed(uint16_t id)
{
    for (int i = 0; i < 2; i++) {
        if (id == PID_SER(2 + i, SF_SLR)) {
            bpin_write(&s_slr[i], param_get(id) != 0);
        }
    }
}

uint16_t board_faults(void) { return 0; }

bool board_cli(int argc, char **argv, void (*print)(const char *))
{
    if (argc == 1 && !strcmp(argv[0], "help")) {
        print("routes  active routes\r\n");
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "routes")) {
        static const char *const names[] = {"off", "rs232_1", "rs232_2", "p1", "p2", "can1", "can2", "can3"};
        for (int r = 0; r < N_ROUTE; r++) {
            int32_t s = param_get(PID_RT(r, RF_SRC)), d = param_get(PID_RT(r, RF_DST));
            if (s) {
                ecu_printf(print, "route%d %s -> %s\r\n", r + 1, names[s], names[d]);
            }
        }
        return true;
    }
    return false;
}

void board_task(void *arg)
{
    (void)arg;
    uint8_t bit = ecu_register_task();
    uint8_t buf[128];
    for (;;) {
        /* serial sources */
        for (int p = 0; p < N_SER; p++) {
            if (!s_ser_up[p]) {
                continue;
            }
            size_t n = uart_port_read(&s_ser[p], buf, sizeof(buf));
            if (!n) {
                continue;
            }
            for (int r = 0; r < N_ROUTE; r++) {
                if (param_get(PID_RT(r, RF_SRC)) == p + 1) {
                    deliver_bytes(r, (uint8_t)param_get(PID_RT(r, RF_DST)), buf, n);
                }
            }
        }
        /* CAN sources */
        can_msg_t m;
        while (xQueueReceive(s_canq, &m, 0) == pdTRUE) {
            for (int r = 0; r < N_ROUTE; r++) {
                if (param_get(PID_RT(r, RF_SRC)) != PORT_CAN1 + m.port || !can_match(r, &m.f)) {
                    continue;
                }
                uint8_t dst = (uint8_t)param_get(PID_RT(r, RF_DST));
                if (dst >= PORT_CAN1) {
                    can_port_t *c = ecu_can((uint8_t)(dst - PORT_CAN1));
                    if (!c || !can_port_send(c, &m.f)) {
                        s_dropped++;
                    }
                } else {
                    deliver_bytes(r, dst, m.f.data, m.f.len);
                }
            }
        }
        for (int p = 0; p < N_SER; p++) {
            txq_drain(p);
        }

        /* statistics */
        uint16_t up = 0, err = 0;
        for (int p = 0; p < N_SER; p++) {
            if (s_ser_up[p]) {
                up |= (uint16_t)(1U << p);
                s_in[1 + 2 * p] = (uint16_t)s_ser[p].rx_bytes;
                s_in[2 + 2 * p] = (uint16_t)s_ser[p].tx_bytes;
                err += (uint16_t)s_ser[p].errors;
            }
        }
        for (uint8_t c = 0; c < 3; c++) {
            can_port_t *cp = ecu_can(c);
            if (cp) {
                up |= (uint16_t)(1U << (4 + c));
                s_in[9 + 2 * c] = (uint16_t)cp->rx_frames;
                s_in[10 + 2 * c] = (uint16_t)cp->tx_frames;
            }
        }
        s_in[0] = up;
        s_in[15] = err;
        s_in[16] = s_dropped;
        ecu_task_alive(bit);
        vTaskDelay(1);
    }
}
