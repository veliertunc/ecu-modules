/* Text console on the STDC14 virtual COM port (board.cli_port).
 *
 *   help                      command list
 *   info                      board, firmware, node, reset cause, uptime
 *   list [prefix]             parameters with value, default, range
 *   get <name>                one parameter
 *   set <name> <value>        change (RAM); "save" makes it persistent
 *   save | defaults | reboot
 *   status                    input/output image
 *   out <index> <value>       write an output image word (commissioning)
 *   stats                     communication counters
 * plus board specific commands (board_cli). */
#ifndef CLI_H
#define CLI_H

void cli_start(void);
void cli_print(const char *s);

#endif
