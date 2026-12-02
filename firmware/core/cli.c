#include "cli.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "board.h"
#include "ecu.h"
#include "param.h"
#include "platform.h"
#include "task.h"
#include "uart_port.h"

static uart_port_t s_uart;
static bool s_open;

void cli_print(const char *s)
{
    if (!s_open) {
        return;
    }
    size_t len = strlen(s);
    while (len) {
        size_t chunk = len > UART_TX_SIZE ? UART_TX_SIZE : len;
        while (!uart_port_write(&s_uart, (const uint8_t *)s, chunk)) {
            vTaskDelay(1);
        }
        s += chunk;
        len -= chunk;
    }
    while (uart_port_busy(&s_uart)) {
        vTaskDelay(1);
    }
}

static void print_param(const param_desc_t *d)
{
    ecu_printf(cli_print, "%-22s %11ld  (default %ld, %ld..%ld)%s  %s\r\n", d->name, (long)param_get(d->id),
               (long)d->def, (long)d->min, (long)d->max, (d->flags & PF_REBOOT) ? " [reboot]" : "",
               d->help ? d->help : "");
}

static void cmd_info(void)
{
    uint32_t uid[3];
    platform_uid(uid);
    ecu_printf(cli_print, "%s %s  fw %d.%d  node %u  dip %u\r\n", board.code, board.name, ECU_FW_MAJOR,
               ECU_FW_MINOR, ecu_node_address(), ecu_dip_value());
    ecu_printf(cli_print, "uid %08lx%08lx%08lx  reset: %s  uptime %lu s  safe:%d  faults:0x%04x%s\r\n",
               (unsigned long)uid[2], (unsigned long)uid[1], (unsigned long)uid[0], platform_reset_cause(),
               (unsigned long)(platform_millis() / 1000U), ecu_in_safe_state(), board_faults(),
               param_dirty() ? "  (unsaved changes)" : "");
}

static void cmd_status(void)
{
    for (uint16_t i = 0; i < board.in_words; i++) {
        ecu_printf(cli_print, "in[%2u]  %-14s %6u  0x%04x\r\n", i, board.in_names ? board.in_names[i] : "",
                   board.in_img[i], board.in_img[i]);
    }
    for (uint16_t i = 0; i < board.out_words; i++) {
        ecu_printf(cli_print, "out[%2u] %-14s %6u  0x%04x\r\n", i, board.out_names ? board.out_names[i] : "",
                   board.out_img[i], board.out_img[i]);
    }
}

static void cmd_stats(void)
{
    for (uint8_t n = 0; n < board.can_count; n++) {
        can_port_t *c = ecu_can(n);
        if (c) {
            ecu_printf(cli_print, "can%u %lu bit/s rx %lu tx %lu ovr %lu txerr %lu busoff %lu psr 0x%08lx\r\n",
                       n + 1, (unsigned long)c->bitrate, (unsigned long)c->rx_frames, (unsigned long)c->tx_frames,
                       (unsigned long)c->rx_overruns, (unsigned long)c->tx_errors, (unsigned long)c->bus_off,
                       (unsigned long)can_port_error_state(c));
        } else {
            ecu_printf(cli_print, "can%u off\r\n", n + 1);
        }
    }
}

static void execute(char *line)
{
    char *argv[8];
    int argc = 0;
    for (char *t = strtok(line, " \t"); t && argc < 8; t = strtok(NULL, " \t")) {
        argv[argc++] = t;
    }
    if (argc == 0) {
        return;
    }
    const char *c = argv[0];
    if (!strcmp(c, "help")) {
        cli_print("info | list [prefix] | get <name> | set <name> <value> | save | defaults | reboot\r\n"
                  "status | out <index> <value> | stats\r\n");
        board_cli(argc, argv, cli_print);
    } else if (!strcmp(c, "info")) {
        cmd_info();
    } else if (!strcmp(c, "list")) {
        for (size_t i = 0; i < param_count(); i++) {
            const param_desc_t *d = param_at(i);
            if (argc < 2 || !strncmp(d->name, argv[1], strlen(argv[1]))) {
                print_param(d);
            }
        }
    } else if (!strcmp(c, "get") && argc == 2) {
        const param_desc_t *d = param_by_name(argv[1]);
        if (d) print_param(d); else cli_print("unknown parameter\r\n");
    } else if (!strcmp(c, "set") && argc == 3) {
        const param_desc_t *d = param_by_name(argv[1]);
        char *end;
        long v = strtol(argv[2], &end, 0);
        if (!d) {
            cli_print("unknown parameter\r\n");
        } else if (*end || !param_set(d->id, (int32_t)v)) {
            ecu_printf(cli_print, "rejected: range %ld..%ld\r\n", (long)d->min, (long)d->max);
        } else {
            board_param_changed(d->id);
            cli_print((d->flags & PF_REBOOT) ? "ok (save + reboot to apply)\r\n" : "ok (not saved)\r\n");
        }
    } else if (!strcmp(c, "save")) {
        cli_print(param_save() ? "saved\r\n" : "save FAILED\r\n");
    } else if (!strcmp(c, "defaults")) {
        param_defaults();
        cli_print("defaults loaded (not saved)\r\n");
    } else if (!strcmp(c, "reboot")) {
        cli_print("rebooting\r\n");
        ecu_request_reboot();
    } else if (!strcmp(c, "status")) {
        cmd_status();
    } else if (!strcmp(c, "out") && argc == 3) {
        unsigned long i = strtoul(argv[1], NULL, 0);
        if (i < board.out_words) {
            board.out_img[i] = (uint16_t)strtol(argv[2], NULL, 0);
            ecu_note_master_activity();
            board_outputs_changed();
            cli_print("ok\r\n");
        } else {
            cli_print("index out of range\r\n");
        }
    } else if (!strcmp(c, "stats")) {
        cmd_stats();
    } else if (!board_cli(argc, argv, cli_print)) {
        cli_print("unknown command, try 'help'\r\n");
    }
}

static void cli_task(void *arg)
{
    (void)arg;
    static char line[96];
    size_t len = 0;
    uint8_t bit = ecu_register_task();
    vTaskDelay(pdMS_TO_TICKS(100));
    cmd_info();
    cli_print("> ");
    for (;;) {
        uint8_t ch;
        while (uart_port_read(&s_uart, &ch, 1)) {
            if (ch == '\r' || ch == '\n') {
                cli_print("\r\n");
                line[len] = 0;
                execute(line);
                len = 0;
                cli_print("> ");
            } else if ((ch == 0x08 || ch == 0x7F) && len) {
                len--;
                cli_print("\b \b");
            } else if (ch >= 0x20 && len < sizeof(line) - 1) {
                line[len++] = (char)ch;
                char echo[2] = {(char)ch, 0};
                cli_print(echo);
            }
        }
        ecu_task_alive(bit);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void cli_start(void)
{
    if (!board.cli_port.uart) {
        return;
    }
    s_open = uart_port_open(&s_uart, &board.cli_port, UART_MODE_PLAIN, (uint32_t)param_get(PID_CLI_BAUD), 0, 1,
                            false);
    if (s_open) {
        xTaskCreate(cli_task, "cli", 512, NULL, ECU_PRIO_CLI, NULL);
    }
}
