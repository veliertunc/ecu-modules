/* Common runtime services shared by all boards. */
#ifndef ECU_H
#define ECU_H

#include <stdbool.h>
#include <stdint.h>

#include "can_port.h"
#include "uart_port.h"

#define ECU_FW_MAJOR 0
#define ECU_FW_MINOR 2

#define ECU_ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* Task priorities (higher = more urgent). */
enum {
    ECU_PRIO_IDLE_APP = 1,
    ECU_PRIO_CLI = 1,
    ECU_PRIO_APP = 3,
    ECU_PRIO_COMM = 4,
    ECU_PRIO_SUPERVISOR = 5,
};

uint8_t ecu_node_address(void);       /* node.addr, board default, DIP switch, or 126 (1..127) */
uint8_t ecu_dip_value(void);
bool ecu_in_safe_state(void);
void ecu_request_reboot(void);
void ecu_task_alive(uint8_t bit);     /* watchdog check-in, bit per task */
uint8_t ecu_register_task(void);      /* returns check-in bit */
can_port_t *ecu_can(uint8_t n);       /* NULL if not open */
void ecu_note_master_activity(void);  /* resets the bus timeout (RPDO, SDO, master heartbeat) */

/* Device information word n (0..ECU_INFO_WORDS-1), same on Modbus 0x0F00+n and SDO 0x2F01 sub n:
 * 0 board id, 1 fw version, 2 node, 3/4 uptime s high/low, 5 faults, 6 safe state, 7 parameters. */
#define ECU_INFO_WORDS 8
uint16_t ecu_info_word(uint8_t n);
/* Command word: 0xA55A save parameters, 0x5AA5 load defaults, 0xDEAD reboot.
 * Returns 0 done, -1 unknown command, -2 failed. */
int ecu_command(uint16_t cmd);

/* CLI output helper usable from board code. */
void ecu_printf(void (*print)(const char *), const char *fmt, ...);

#endif
