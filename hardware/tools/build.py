"""Generate every ecu_modules KiCad project.

    python hardware/tools/build.py [--kicad-symbols DIR] [--footprints LIST] [board ...]

--kicad-symbols  KiCad 9 symbol library directory (only needed when a symbol is
                 not yet in hardware/lib/symbols/kicad9_cache.kicad_sym).
--footprints     text file of "Lib:Footprint" names to validate footprints against.
"""
import argparse
import importlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import customsyms  # noqa: E402
import fwpins  # noqa: E402
from kigen import GenError, SymbolLibrary, _prop_val  # noqa: E402

HW = os.path.dirname(HERE)
BOARDS = ["mcm", "ccm", "acm", "dcm", "iom"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kicad-symbols")
    ap.add_argument("--footprints")
    ap.add_argument("--cubemx-gpio-db", help="CubeMX GPIO-STM32G47x_gpio_v1_0_Modes.xml to refresh the AF cache")
    ap.add_argument("boards", nargs="*", default=BOARDS)
    a = ap.parse_args()

    libdir = os.path.join(HW, "lib", "symbols")
    os.makedirs(libdir, exist_ok=True)
    symlib = SymbolLibrary(os.path.join(libdir, "kicad9_cache.kicad_sym"),
                           os.path.join(libdir, "ecu_st.kicad_sym"), a.kicad_symbols)
    customsyms.register(symlib)
    fps = None
    if a.footprints:
        fps = {l.strip() for l in open(a.footprints, encoding="utf-8") if l.strip()}

    aftab = fwpins.AfTable(os.path.join(HW, "lib", "stm32g47x_af.json"), a.cubemx_gpio_db)
    fw = os.path.join(os.path.dirname(HW), "firmware", "boards")
    failed = False
    for code in a.boards:
        mod = importlib.import_module("boards." + code)
        try:
            board = mod.build(symlib)
            flags = board.write(os.path.join(HW, "boards", code))
        except GenError as e:
            print("ERROR", e)
            failed = True
            continue
        try:
            for i in board.insts:
                if i.afcheck:
                    fwpins.write_header(board, i, aftab, os.path.join(fw, code, "board_pins.h"))
        except ValueError as e:
            print("ERROR", e)
            failed = True
        if fps is not None:
            for i in board.insts:
                fp = i.footprint or _prop_val(i.info, "Footprint")
                if not i.info.is_power and fp not in fps:
                    print("ERROR %s: %s footprint '%s' not in KiCad library" % (code, i.ref, fp))
                    failed = True
        nparts = len({i.ref for i in board.insts if not i.info.is_power})
        print("%-4s ok: %d sheets, %d parts, %d nets, PWR_FLAG on %s" % (
            code, len(board.sheets) + 1, nparts, len(board.nets()), ", ".join(flags) or "-"))
    symlib.save()
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
