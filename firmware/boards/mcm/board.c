/* MCM - Master Controller Module: Modbus RTU master on two system-bus segments,
 * 3x CAN, RS-232 service port (Modbus slave for HMI/PC), CLI on the VCP.
 *
 * Polling is defined entirely by parameters:
 *   pollN.seg (0 off, 1 BUS1, 2 BUS2), .node, .fc (3 holding / 4 input), .reg, .count,
 *   .period_ms, .img (offset in the input data area)            N = 1..16
 *   writeN.seg, .node, .reg, .count, .img (offset in the output image), .period_ms   N = 1..8
 *
 * Input image (also sent as CAN TPDOs and readable on the service port):
 *   [0] poll entry OK bits (bit n = pollN+1 answered last time)
 *   [1] write entry OK bits   [2] BUS1 timeouts   [3] BUS2 timeouts
 *   [4] BUS1 errors   [5] BUS2 errors   [6..7] reserved
 *   [8..127] data area: poll results at 8 + pollN.img
 * Output image: [0..63] values sent by the write entries (writeN.img). */
#include <string.h>

#include "board_util.h"
#include "ecu.h"
#include "modbus.h"
#include "platform.h"

#define N_POLL 16
#define N_WRITE 8
#define DATA_OFF 8
#define IN_WORDS 128
#define OUT_WORDS 64

enum {
    PID_B1_BAUD = 100, PID_B1_PARITY, PID_B1_STOP, PID_B1_SLOW,
    PID_B2_BAUD = 110, PID_B2_PARITY, PID_B2_STOP, PID_B2_SLOW,
    PID_RSP_TIMEOUT = 120,
};
#define PID_POLL(n, f)  (200 + 8 * (n) + (f))
enum { PF_SEG, PF_NODE, PF_FC, PF_REG, PF_COUNT, PF_PERIOD, PF_IMG };
#define PID_WR(n, f)    (400 + 8 * (n) + (f))
enum { WF_SEG, WF_NODE, WF_REG, WF_COUNT, WF_IMG, WF_PERIOD };

#define POLL_PARAMS(n, s)                                                                                \
    {PID_POLL(n, PF_SEG), s ".seg", 0, 0, 2, PF_RW, 0, "0 off, 1 BUS1, 2 BUS2"},                         \
    {PID_POLL(n, PF_NODE), s ".node", 1, 1, 247, PF_RW, 0, "slave address"},                             \
    {PID_POLL(n, PF_FC), s ".fc", 4, 3, 4, PF_RW, 0, "3 holding, 4 input registers"},                    \
    {PID_POLL(n, PF_REG), s ".reg", 0, 0, 0xFFFF, PF_RW, 0, "first register"},                            \
    {PID_POLL(n, PF_COUNT), s ".count", 4, 1, 16, PF_RW, 0, "registers"},                                 \
    {PID_POLL(n, PF_PERIOD), s ".period_ms", 100, 10, 60000, PF_RW, 0, "poll period"},                    \
    {PID_POLL(n, PF_IMG), s ".img", 0, 0, IN_WORDS - DATA_OFF - 1, PF_RW, 0, "offset in input data area"}

#define WR_PARAMS(n, s)                                                                                   \
    {PID_WR(n, WF_SEG), s ".seg", 0, 0, 2, PF_RW, 0, "0 off, 1 BUS1, 2 BUS2"},                            \
    {PID_WR(n, WF_NODE), s ".node", 1, 0, 247, PF_RW, 0, "slave address, 0 = broadcast"},                 \
    {PID_WR(n, WF_REG), s ".reg", 0, 0, 0xFFFF, PF_RW, 0, "first holding register"},                       \
    {PID_WR(n, WF_COUNT), s ".count", 1, 1, 16, PF_RW, 0, "registers"},                                    \
    {PID_WR(n, WF_IMG), s ".img", 0, 0, OUT_WORDS - 1, PF_RW, 0, "offset in output image"},                \
    {PID_WR(n, WF_PERIOD), s ".period_ms", 100, 10, 60000, PF_RW, 0, "write period"}

static const param_desc_t s_params[] = {
    {PID_B1_BAUD, "bus1.baud", 115200, 1200, 1000000, PF_REBOOT, 0, "segment 1 baud rate"},
    {PID_B1_PARITY, "bus1.parity", 2, 0, 2, PF_REBOOT, 0, "0 none, 1 odd, 2 even"},
    {PID_B1_STOP, "bus1.stop", 1, 1, 2, PF_REBOOT, 0, "stop bits"},
    {PID_B1_SLOW, "bus1.slow", 1, 0, 1, PF_RW, 0, "1 = 250 kbps slew limit (STR485 SLR)"},
    {PID_B2_BAUD, "bus2.baud", 115200, 1200, 1000000, PF_REBOOT, 0, "segment 2 baud rate"},
    {PID_B2_PARITY, "bus2.parity", 2, 0, 2, PF_REBOOT, 0, "0 none, 1 odd, 2 even"},
    {PID_B2_STOP, "bus2.stop", 1, 1, 2, PF_REBOOT, 0, "stop bits"},
    {PID_B2_SLOW, "bus2.slow", 1, 0, 1, PF_RW, 0, "1 = 250 kbps slew limit (STR485 SLR)"},
    {PID_RSP_TIMEOUT, "bus.response_ms", 50, 5, 1000, PF_RW, 0, "slave response timeout"},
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
    board_uart_t hw;
    board_pin_t slr, led;
    uint16_t pid_baud, pid_slow;
    uint8_t seg;
    uart_port_t uart;
    mb_master_t mb;
    bool up;
} segment_t;

static segment_t s_seg[2] = {
    {.name = "bus1", .hw = {USART2, BPIN_AF(BUS1_TX), BPIN_AF(BUS1_RX), BPIN_AF(BUS1_DE)},
     .slr = BPIN(BUS1_SLR), .led = BPIN(LED_BUS1), .pid_baud = PID_B1_BAUD, .pid_slow = PID_B1_SLOW, .seg = 1},
    {.name = "bus2", .hw = {USART3, BPIN_AF(BUS2_TX), BPIN_AF(BUS2_RX), BPIN_AF(BUS2_DE)},
     .slr = BPIN(BUS2_SLR), .led = BPIN(LED_BUS2), .pid_baud = PID_B2_BAUD, .pid_slow = PID_B2_SLOW, .seg = 2},
};

static void set_ok_bit(volatile uint16_t *w, int n, bool ok)
{
    taskENTER_CRITICAL();
    if (ok) *w |= (uint16_t)(1U << n); else *w &= (uint16_t)~(1U << n);
    taskEXIT_CRITICAL();
}

static void segment_task(void *arg)
{
    segment_t *s = arg;
    uint8_t bit = ecu_register_task();
    uint32_t next_poll[N_POLL] = {0}, next_wr[N_WRITE] = {0};
    for (;;) {
        bool any_ok = false, any = false;
        uint32_t now = platform_millis();
        s->mb.timeout_ms = (uint32_t)param_get(PID_RSP_TIMEOUT);
        for (int n = 0; n < N_POLL; n++) {
            if (param_get(PID_POLL(n, PF_SEG)) != s->seg || (int32_t)(now - next_poll[n]) < 0) {
                continue;
            }
            next_poll[n] = now + (uint32_t)param_get(PID_POLL(n, PF_PERIOD));
            uint16_t count = (uint16_t)param_get(PID_POLL(n, PF_COUNT));
            uint16_t img = (uint16_t)param_get(PID_POLL(n, PF_IMG));
            uint16_t vals[16];
            if (DATA_OFF + img + count > IN_WORDS) {
                count = (uint16_t)(IN_WORDS - DATA_OFF - img);
            }
            int r = mb_master_read(&s->mb, (uint8_t)param_get(PID_POLL(n, PF_NODE)),
                                   (uint8_t)param_get(PID_POLL(n, PF_FC)), (uint16_t)param_get(PID_POLL(n, PF_REG)),
                                   count, vals);
            if (r == 0) {
                for (uint16_t i = 0; i < count; i++) {
                    s_in[DATA_OFF + img + i] = vals[i];
                }
            }
            set_ok_bit(&s_in[0], n, r == 0);
            any = true;
            any_ok |= r == 0;
            ecu_task_alive(bit);
        }
        for (int n = 0; n < N_WRITE; n++) {
            if (param_get(PID_WR(n, WF_SEG)) != s->seg || (int32_t)(now - next_wr[n]) < 0) {
                continue;
            }
            next_wr[n] = now + (uint32_t)param_get(PID_WR(n, WF_PERIOD));
            uint16_t count = (uint16_t)param_get(PID_WR(n, WF_COUNT));
            uint16_t img = (uint16_t)param_get(PID_WR(n, WF_IMG));
            uint16_t vals[16];
            if (img + count > OUT_WORDS) {
                count = (uint16_t)(OUT_WORDS - img);
            }
            for (uint16_t i = 0; i < count; i++) {
                vals[i] = s_out[img + i];
            }
            uint8_t node = (uint8_t)param_get(PID_WR(n, WF_NODE));
            int r = mb_master_write(&s->mb, node, (uint16_t)param_get(PID_WR(n, WF_REG)), count, vals);
            set_ok_bit(&s_in[1], n, r == 0 || (node == 0 && r == -1));   /* broadcast: no reply */
            ecu_task_alive(bit);
        }
        s_in[2 + s->seg - 1] = (uint16_t)s->mb.timeouts;
        s_in[4 + s->seg - 1] = (uint16_t)s->mb.errors;
        bpin_write(&s->led, !(any && any_ok));        /* bus LED on (low) while polling succeeds */
        ecu_task_alive(bit);
        vTaskDelay(1);
    }
}

void board_init(void)
{
    for (int i = 0; i < 2; i++) {
        segment_t *s = &s_seg[i];
        platform_pin_out(s->slr.port, s->slr.pin, false, param_get(s->pid_slow) != 0);
        platform_pin_out(s->led.port, s->led.pin, false, true);
        s->up = uart_port_open(&s->uart, &s->hw, UART_MODE_RS485, (uint32_t)param_get(s->pid_baud),
                               (uint8_t)param_get(s->pid_baud + 1), (uint8_t)param_get(s->pid_baud + 2), true);
        if (s->up) {
            mb_master_init(&s->mb, &s->uart, (uint32_t)param_get(PID_RSP_TIMEOUT));
            xTaskCreate(segment_task, s->name, 512, s, ECU_PRIO_COMM, NULL);
        }
    }
    /* RS-232 service port handshake lines: RTS asserted, CTS not used by Modbus */
    platform_pin_out(PIN_RS232_RTS_PORT, PIN_RS232_RTS_PIN, false, false);
    platform_pin_in(PIN_RS232_CTS_PORT, PIN_RS232_CTS_PIN, GPIO_PULLDOWN);
}

void board_safe_state(bool on) { (void)on; }
void board_outputs_changed(void) {}

void board_param_changed(uint16_t id)
{
    for (int i = 0; i < 2; i++) {
        if (id == s_seg[i].pid_slow) {
            bpin_write(&s_seg[i].slr, param_get(id) != 0);
        }
    }
}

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

bool board_cli(int argc, char **argv, void (*print)(const char *))
{
    if (argc == 1 && !strcmp(argv[0], "help")) {
        print("polls   poll table state\r\n");
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "polls")) {
        for (int n = 0; n < N_POLL; n++) {
            if (param_get(PID_POLL(n, PF_SEG))) {
                ecu_printf(print, "poll%d bus%ld node %ld fc%ld reg %ld x%ld -> in[%ld]  %s\r\n", n + 1,
                           (long)param_get(PID_POLL(n, PF_SEG)), (long)param_get(PID_POLL(n, PF_NODE)),
                           (long)param_get(PID_POLL(n, PF_FC)), (long)param_get(PID_POLL(n, PF_REG)),
                           (long)param_get(PID_POLL(n, PF_COUNT)), (long)(DATA_OFF + param_get(PID_POLL(n, PF_IMG))),
                           (s_in[0] >> n) & 1U ? "ok" : "FAIL");
            }
        }
        for (int i = 0; i < 2; i++) {
            ecu_printf(print, "%s requests %lu timeouts %lu errors %lu\r\n", s_seg[i].name,
                       (unsigned long)s_seg[i].mb.requests, (unsigned long)s_seg[i].mb.timeouts,
                       (unsigned long)s_seg[i].mb.errors);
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
