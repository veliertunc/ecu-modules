"""CCM - Communication Module: all-in-one RS-232 / RS-485 / RS-422 gateway."""
import blocks as B
from kigen import Board

MCU = "MCU_ST_STM32G4:STM32G474RETx"


def rs485_422_port(sh, p):
    """Two STR485 per port (RULES.md 4.5): T drives Y/Z, R listens on A/B.
    RS-422: 4 wires. RS-485 2-wire: fit LINK jumpers (Y-A, Z-B)."""
    sh.group("RS-485/RS-422 port %s (2x STR485)" % p)
    B.conn(sh, [p + "_Y", p + "_Z", p + "_A", p + "_B", "GND"], p)
    B.str485(sh, p + "_Y", p + "_Z", "NC", p + "_TX", p + "_DE", "+3V3", p + "_SLR")
    B.str485(sh, p + "_A", p + "_B", p + "_RX", "GND", "GND", "GND", p + "_SLR")
    B.termination(sh, p + "_Y", p + "_Z", p + "_TTX")
    B.termination(sh, p + "_A", p + "_B", p + "_TRX")
    B.jumper(sh, p + "_Y", p + "_A", "LINK_A")
    B.jumper(sh, p + "_Z", p + "_B", "LINK_B")


def build(symlib):
    b = Board("ccm", "Communication Module", symlib, comments=[
        "2x RS-232 (ST3232, TX/RX/RTS/CTS), 2x RS-485/RS-422 (STR485 pair, 20 Mbps / 250 kbps)",
        "System bus RS-485 on UART5, debug VCP on LPUART1"])
    b.root_notes.append("CCM - Communication Module (gateway)\n"
                        "MCU STM32G474RET6.\n"
                        "RS232_1: USART1 PC4/PC5 + RTS PA12 / CTS PA11.  RS232_2: UART4 PC10/PC11 + RTS PA15 / CTS PB7.\n"
                        "P1: USART2 PA2/PA3, DE PA1.  P2: USART3 PB10/PB11, DE PB14.  Bus: UART5 PC12/PD2, DE PB4.\n"
                        "Per RS-485/422 port: LINK_A + LINK_B fitted = RS-485 2-wire, removed = RS-422 4-wire.\n"
                        "SLR GPIO low = 20 Mbps, high = 250 kbps (STR485 DS12713).")

    B.power_supply(b.sheet("power", "Power supply"))
    B.bus_node(b.sheet("bus", "System bus"))

    m = b.sheet("mcu", "MCU")
    assign = {
        "PC4": ("RS232_1_TX", "USART1_TX"), "PC5": ("RS232_1_RX", "USART1_RX"),
        "PA12": ("RS232_1_RTS", "USART1_RTS"), "PA11": ("RS232_1_CTS", "USART1_CTS"),
        "PC10": ("RS232_2_TX", "UART4_TX"), "PC11": ("RS232_2_RX", "UART4_RX"),
        "PA15": ("RS232_2_RTS", "UART4_RTS"), "PB7": ("RS232_2_CTS", "UART4_CTS"),
        "PA2": ("P1_TX", "USART2_TX"), "PA3": ("P1_RX", "USART2_RX"), "PA1": ("P1_DE", "USART2_DE"),
        "PB10": ("P2_TX", "USART3_TX"), "PB11": ("P2_RX", "USART3_RX"), "PB14": ("P2_DE", "USART3_DE"),
        "PC12": ("BUS_TX", "UART5_TX"), "PD2": ("BUS_RX", "UART5_RX"), "PB4": ("BUS_DE", "UART5_DE"),
        "PC1": ("VCP_TX", "LPUART1_TX"), "PC0": ("VCP_RX", "LPUART1_RX"),
        "PB0": ("P1_SLR", "GPIO_Output"), "PB1": ("P2_SLR", "GPIO_Output"),
        "PC6": ("ADDR0", "GPIO_Input"), "PC7": ("ADDR1", "GPIO_Input"),
        "PC8": ("ADDR2", "GPIO_Input"), "PC9": ("ADDR3", "GPIO_Input"),
        "PB12": ("LED_RUN", "GPIO_Output"), "PB13": ("LED_FAULT", "GPIO_Output")}
    B.mcu(m, b, MCU, "STM32G474RETx", assign, vcp=("VCP_TX", "VCP_RX"),
          leds={"LED_RUN": "green", "LED_FAULT": "red"}, dip=["ADDR0", "ADDR1", "ADDR2", "ADDR3"])

    r2 = b.sheet("rs232", "RS-232 ports")
    B.rs232_port(r2, "RS232_1")
    B.rs232_port(r2, "RS232_2")

    r4 = b.sheet("rs485", "RS-485 / RS-422 ports")
    rs485_422_port(r4, "P1")
    rs485_422_port(r4, "P2")
    return b
