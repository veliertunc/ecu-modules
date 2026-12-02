#include "modbus.h"

#include <string.h>

#include "FreeRTOS.h"
#include "board.h"
#include "crc.h"
#include "ecu.h"
#include "param.h"
#include "platform.h"
#include "task.h"

/* ------------------------------------------------------------------ map */
static uint16_t s_param_hi_stage;

static int read_input(uint16_t a, uint16_t *v)
{
    if (a < board.in_words) {
        *v = board.in_img[a];
        return MB_EX_NONE;
    }
    if (a >= MB_REG_INFO && a < MB_REG_INFO + 8) {
        uint32_t up = platform_millis() / 1000U;
        switch (a - MB_REG_INFO) {
        case 0: *v = board.board_id; break;
        case 1: *v = (uint16_t)((ECU_FW_MAJOR << 8) | ECU_FW_MINOR); break;
        case 2: *v = ecu_node_address(); break;
        case 3: *v = (uint16_t)(up >> 16); break;
        case 4: *v = (uint16_t)up; break;
        case 5: *v = board_faults(); break;
        case 6: *v = ecu_in_safe_state() ? 1U : 0U; break;
        default: *v = (uint16_t)param_count(); break;
        }
        return MB_EX_NONE;
    }
    return MB_EX_ADDR;
}

static int read_holding(uint16_t a, uint16_t *v)
{
    if (a < board.out_words) {
        *v = board.out_img[a];
        return MB_EX_NONE;
    }
    if (a == MB_REG_COMMAND) {
        *v = param_dirty() ? 1U : 0U;
        return MB_EX_NONE;
    }
    if (a >= MB_REG_PARAM) {
        uint16_t id = (uint16_t)((a - MB_REG_PARAM) / 2U);
        if (!param_by_id(id)) {
            return MB_EX_ADDR;
        }
        uint32_t val = (uint32_t)param_get(id);
        *v = ((a - MB_REG_PARAM) & 1U) ? (uint16_t)val : (uint16_t)(val >> 16);
        return MB_EX_NONE;
    }
    return MB_EX_ADDR;
}

static int write_holding(uint16_t a, uint16_t v, bool *outputs_changed)
{
    if (a < board.out_words) {
        board.out_img[a] = v;
        *outputs_changed = true;
        return MB_EX_NONE;
    }
    if (a == MB_REG_COMMAND) {
        if (v == 0xA55A) return param_save() ? MB_EX_NONE : MB_EX_FAIL;
        if (v == 0x5AA5) { param_defaults(); return MB_EX_NONE; }
        if (v == 0xDEAD) { ecu_request_reboot(); return MB_EX_NONE; }
        return MB_EX_VALUE;
    }
    if (a >= MB_REG_PARAM) {
        uint16_t id = (uint16_t)((a - MB_REG_PARAM) / 2U);
        if (!param_by_id(id)) {
            return MB_EX_ADDR;
        }
        if (((a - MB_REG_PARAM) & 1U) == 0U) {
            s_param_hi_stage = v;
            return MB_EX_NONE;
        }
        int32_t val = (int32_t)(((uint32_t)s_param_hi_stage << 16) | v);
        s_param_hi_stage = 0;
        if (!param_set(id, val)) {
            return MB_EX_VALUE;
        }
        board_param_changed(id);
        return MB_EX_NONE;
    }
    return MB_EX_ADDR;
}

static size_t exception(uint8_t fc, int ex, uint8_t *rsp)
{
    rsp[0] = (uint8_t)(fc | 0x80U);
    rsp[1] = (uint8_t)ex;
    return 2;
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

size_t mb_process_pdu(const uint8_t *req, size_t len, uint8_t *rsp)
{
    uint8_t fc = req[0];
    bool changed = false;
    if (len < 5) {
        return exception(fc, MB_EX_VALUE, rsp);
    }
    uint16_t a = be16(&req[1]);
    uint16_t n = be16(&req[3]);
    size_t r = 0;

    switch (fc) {
    case 0x01:   /* read coils: bits of output word 0 */
    case 0x02: { /* read discrete inputs: bits of input word 0 */
        if (n == 0 || n > 16 || a + n > 16) return exception(fc, MB_EX_ADDR, rsp);
        uint16_t w = fc == 0x01 ? board.out_img[0] : board.in_img[0];
        uint16_t bits = (uint16_t)((w >> a) & ((1U << n) - 1U));
        rsp[0] = fc;
        rsp[1] = (uint8_t)((n + 7) / 8);
        rsp[2] = (uint8_t)bits;
        rsp[3] = (uint8_t)(bits >> 8);
        return 2U + rsp[1];
    }
    case 0x03:
    case 0x04:
        if (n == 0 || n > 125) return exception(fc, MB_EX_VALUE, rsp);
        rsp[0] = fc;
        rsp[1] = (uint8_t)(n * 2);
        for (uint16_t i = 0; i < n; i++) {
            uint16_t v;
            int ex = fc == 0x03 ? read_holding((uint16_t)(a + i), &v) : read_input((uint16_t)(a + i), &v);
            if (ex) return exception(fc, ex, rsp);
            rsp[2 + 2 * i] = (uint8_t)(v >> 8);
            rsp[3 + 2 * i] = (uint8_t)v;
        }
        return 2U + 2U * n;
    case 0x05:   /* write single coil */
        if (a >= 16 || (n != 0xFF00 && n != 0x0000)) return exception(fc, MB_EX_VALUE, rsp);
        if (n) board.out_img[0] |= (uint16_t)(1U << a); else board.out_img[0] &= (uint16_t)~(1U << a);
        board_outputs_changed();
        memcpy(rsp, req, 5);
        return 5;
    case 0x06: {
        int ex = write_holding(a, n, &changed);
        if (ex) return exception(fc, ex, rsp);
        if (changed) board_outputs_changed();
        memcpy(rsp, req, 5);
        return 5;
    }
    case 0x0F: { /* write multiple coils */
        if (len < 7 || n == 0 || a + n > 16) return exception(fc, MB_EX_ADDR, rsp);
        uint16_t bits = (uint16_t)(req[6] | (len > 7 ? req[7] << 8 : 0));
        uint16_t mask = (uint16_t)(((1U << n) - 1U) << a);
        board.out_img[0] = (uint16_t)((board.out_img[0] & ~mask) | ((bits << a) & mask));
        board_outputs_changed();
        memcpy(rsp, req, 5);
        return 5;
    }
    case 0x10: {
        if (n == 0 || n > 123 || len < 6U + 2U * n) return exception(fc, MB_EX_VALUE, rsp);
        for (uint16_t i = 0; i < n; i++) {
            int ex = write_holding((uint16_t)(a + i), be16(&req[6 + 2 * i]), &changed);
            if (ex) return exception(fc, ex, rsp);
        }
        if (changed) board_outputs_changed();
        memcpy(rsp, req, 5);
        return 5;
    }
    default:
        return exception(fc, MB_EX_FUNC, rsp);
    }
    (void)r;
}

/* ------------------------------------------------------------------ slave */
static uint32_t frame_gap(const uart_port_t *p)
{
    /* Modbus over serial line V1.02: t3.5 = 3.5 chars, fixed 1.75 ms above 19200 baud. */
    return p->baud > 19200 ? 1750U : (uart_port_char_us(p) * 7U) / 2U;
}

void mb_slave_init(mb_slave_t *s, uart_port_t *port, uint8_t addr)
{
    memset(s, 0, sizeof(*s));
    s->port = port;
    s->addr = addr;
    s->gap_us = frame_gap(port);
}

void mb_slave_poll(mb_slave_t *s)
{
    uint8_t tmp[64];
    size_t n;
    while ((n = uart_port_read(s->port, tmp, sizeof(tmp))) > 0) {
        if (s->len + n <= sizeof(s->frame)) {
            memcpy(&s->frame[s->len], tmp, n);
            s->len += n;
        } else {
            s->len = 0;     /* overlong: discard */
        }
    }
    if (s->len == 0 || (uint32_t)(platform_micros() - s->port->last_rx_us) < s->gap_us) {
        return;
    }
    size_t len = s->len;
    s->len = 0;
    if (len < 4) {
        return;
    }
    if (crc16_modbus(s->frame, len - 2) != (uint16_t)(s->frame[len - 2] | (s->frame[len - 1] << 8))) {
        s->crc_errors++;
        return;
    }
    uint8_t addr = s->frame[0];
    if (addr != s->addr && addr != 0) {
        return;
    }
    s->frames++;
    s->last_valid_ms = platform_millis();
    static uint8_t rsp[MB_FRAME_MAX];
    size_t r = mb_process_pdu(&s->frame[1], len - 3, &rsp[1]);
    if (addr == 0 || r == 0) {
        return;      /* broadcast: no reply */
    }
    if (rsp[1] & 0x80U) {
        s->exceptions++;
    }
    rsp[0] = s->addr;
    uint16_t crc = crc16_modbus(rsp, r + 1);
    rsp[r + 1] = (uint8_t)crc;
    rsp[r + 2] = (uint8_t)(crc >> 8);
    while (uart_port_busy(s->port)) {
        vTaskDelay(1);
    }
    uart_port_write(s->port, rsp, r + 3);
}

/* ------------------------------------------------------------------ master */
void mb_master_init(mb_master_t *m, uart_port_t *port, uint32_t timeout_ms)
{
    memset(m, 0, sizeof(*m));
    m->port = port;
    m->timeout_ms = timeout_ms;
    m->gap_us = frame_gap(port);
}

static int transact(mb_master_t *m, uint8_t *frame, size_t len, uint8_t *rsp, size_t *rlen)
{
    uint16_t crc = crc16_modbus(frame, len);
    frame[len++] = (uint8_t)crc;
    frame[len++] = (uint8_t)(crc >> 8);
    m->requests++;
    uart_port_flush_rx(m->port);
    if (!uart_port_write(m->port, frame, len)) {
        m->errors++;
        return -1;
    }
    uint32_t start = platform_millis();
    size_t got = 0;
    for (;;) {
        vTaskDelay(1);
        got += uart_port_read(m->port, &rsp[got], MB_FRAME_MAX - got);
        if (got && !uart_port_busy(m->port) &&
            (uint32_t)(platform_micros() - m->port->last_rx_us) >= m->gap_us) {
            break;
        }
        if (platform_millis() - start > m->timeout_ms) {
            m->timeouts++;
            return -1;
        }
    }
    if (got < 5 || crc16_modbus(rsp, got - 2) != (uint16_t)(rsp[got - 2] | (rsp[got - 1] << 8)) ||
        rsp[0] != frame[0]) {
        m->errors++;
        return -2;
    }
    if (rsp[1] & 0x80U) {
        m->errors++;
        return rsp[2];
    }
    *rlen = got;
    vTaskDelay(pdMS_TO_TICKS(2));    /* inter-frame gap before the next request */
    return 0;
}

int mb_master_read(mb_master_t *m, uint8_t node, uint8_t fc, uint16_t reg, uint16_t count, uint16_t *out)
{
    uint8_t *f = m->tx;
    uint8_t *rsp = m->rx;
    size_t rlen = 0;
    if (count == 0 || count > 125) {
        return MB_EX_VALUE;
    }
    f[0] = node; f[1] = fc;
    f[2] = (uint8_t)(reg >> 8); f[3] = (uint8_t)reg;
    f[4] = (uint8_t)(count >> 8); f[5] = (uint8_t)count;
    int r = transact(m, f, 6, rsp, &rlen);
    if (r) {
        return r;
    }
    if (rsp[2] != count * 2U || rlen < 5U + 2U * count) {
        m->errors++;
        return -2;
    }
    for (uint16_t i = 0; i < count; i++) {
        out[i] = be16(&rsp[3 + 2 * i]);
    }
    return 0;
}

int mb_master_write(mb_master_t *m, uint8_t node, uint16_t reg, uint16_t count, const uint16_t *val)
{
    uint8_t *f = m->tx;
    uint8_t *rsp = m->rx;
    size_t rlen = 0;
    if (count == 0 || count > 123) {
        return MB_EX_VALUE;
    }
    f[0] = node; f[1] = 0x10;
    f[2] = (uint8_t)(reg >> 8); f[3] = (uint8_t)reg;
    f[4] = (uint8_t)(count >> 8); f[5] = (uint8_t)count;
    f[6] = (uint8_t)(count * 2);
    for (uint16_t i = 0; i < count; i++) {
        f[7 + 2 * i] = (uint8_t)(val[i] >> 8);
        f[8 + 2 * i] = (uint8_t)val[i];
    }
    return transact(m, f, 7U + 2U * count, rsp, &rlen);
}
