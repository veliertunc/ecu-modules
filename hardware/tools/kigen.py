"""kigen - generate KiCad 9 hierarchical schematics from a Python netlist.

Every part pin is connected by a short wire stub ending in a net label (local
or global) or a power symbol. Connectivity is therefore exact and checkable;
the drawing is "label style", which is normal for generated schematics.

The generator performs the checks listed in RULES.md section 4.1.
"""
import copy
import csv
import datetime
import json
import math
import os
import re
import uuid

from sexpr import Sym, dumps, find, findall, parse

KICAD_SCH_VERSION = 20250114
KICAD_SYM_VERSION = 20241209
NS = uuid.UUID("6f1c8a52-5c1e-4a8e-9e1c-0ec0de0d0c0d")
GRID = 2.54
STUB = 2.54
CHAR_W = 1.05            # approx. advance of 1.27 mm KiCad font
PAPERS = [("A4", 297, 210), ("A3", 420, 297), ("A2", 594, 420), ("A1", 841, 594), ("A0", 1189, 841)]

POWER_SYMBOLS = {"GND": "power:GND", "+3V3": "power:+3V3", "+5V": "power:+5V"}
POWER_NETS = {"GND", "+3V3", "+5V", "+5V_CAN", "+3V3A", "VIN", "VIN_PROT", "AVDD", "VDO", "VMOT"}
# body direction of each power symbol at rotation 0 (lib coords, y up)
POWER_UP = {"power:+3V3", "power:+5V", "power:VCC", "power:PWR_FLAG"}

# MCU pin functions that are valid without being an "alternate"
SPECIAL_FUNCS = {"GPIO_Input", "GPIO_Output", "GPIO_EXTI", "NRST", "BOOT0", "Analog", "Power"}


def uid(*parts):
    return str(uuid.uuid5(NS, "/".join(str(p) for p in parts)))


def S(x):
    return Sym(x)


def font(size=1.27, bold=False):
    f = [S("font"), [S("size"), size, size]]
    if bold:
        f += [[S("thickness"), round(size * 0.2, 3)], [S("bold"), S("yes")]]
    return f


def effects(hide=False, justify=None, size=1.27, bold=False):
    e = [S("effects"), font(size, bold)]
    if justify:
        e.append([S("justify")] + [S(j) for j in justify.split()])
    if hide:
        e.append([S("hide"), S("yes")])
    return e


def snap(v, g=GRID):
    return round(math.ceil(round(v / g, 6)) * g, 4)


class GenError(Exception):
    pass


# --------------------------------------------------------------------------
# Symbol library handling
# --------------------------------------------------------------------------
class SymbolLibrary:
    """Resolves lib_ids to flattened symbol S-expressions.

    Official symbols come from a KiCad 9 library checkout (source_dir) the
    first time, then from a frozen cache file kept in the repository.
    """

    def __init__(self, cache_path, custom_path, source_dir=None):
        self.cache_path = cache_path
        self.custom_path = custom_path
        self.source_dir = source_dir
        self.cache = {}
        self.custom = {}
        self.raw = {}
        self.used = set()
        if os.path.exists(cache_path):
            for s in findall(parse(open(cache_path, encoding="utf-8").read()), "symbol"):
                self.cache[s[1]] = s
        if os.path.exists(custom_path):
            for s in findall(parse(open(custom_path, encoding="utf-8").read()), "symbol"):
                self.custom["ecu_st:" + s[1]] = self._named(s, "ecu_st:" + s[1])

    @staticmethod
    def _named(s, lib_id):
        s = copy.deepcopy(s)
        s[1] = lib_id
        return s

    def _rawlib(self, nick):
        if nick not in self.raw:
            if not self.source_dir:
                raise GenError("symbol library '%s' not cached; pass --kicad-symbols <dir>" % nick)
            p = os.path.join(self.source_dir, nick + ".kicad_sym")
            self.raw[nick] = {s[1]: s for s in findall(parse(open(p, encoding="utf-8").read()), "symbol")}
        return self.raw[nick]

    def flatten(self, nick, name):
        lib = self._rawlib(nick)
        if name not in lib:
            raise GenError("symbol %s:%s not found" % (nick, name))
        s = lib[name]
        e = find(s, "extends")
        if not e:
            return copy.deepcopy(s)
        base = self.flatten(nick, e[1])
        dprops = {p[1]: p for p in findall(s, "property")}
        out = [S("symbol"), name]
        inserted = False
        for item in base[2:]:
            if isinstance(item, list) and item[0] == "property":
                out.append(copy.deepcopy(dprops.pop(item[1], item)))
            elif isinstance(item, list) and item[0] == "symbol":
                if not inserted:
                    out.extend(copy.deepcopy(list(dprops.values())))
                    dprops.clear()
                    inserted = True
                sub = copy.deepcopy(item)
                sub[1] = name + sub[1][len(base[1]):]
                out.append(sub)
            else:
                out.append(copy.deepcopy(item))
        return out

    def add_custom(self, name, sexpr):
        self.custom["ecu_st:" + name] = self._named(sexpr, "ecu_st:" + name)

    def get(self, lib_id):
        self.used.add(lib_id)
        if lib_id in self.custom:
            return self.custom[lib_id]
        if lib_id not in self.cache:
            nick, name = lib_id.split(":", 1)
            self.cache[lib_id] = self._named(self.flatten(nick, name), lib_id)
        return self.cache[lib_id]

    def save(self):
        official = [self.cache[k] for k in sorted(self.cache) if k in self.used or not self.source_dir]
        hdr = [S("kicad_symbol_lib"), [S("version"), KICAD_SYM_VERSION],
               [S("generator"), "ecu_kigen"], [S("generator_version"), "9.0"]]
        with open(self.cache_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(dumps(hdr + official) + "\n")
        custom = []
        for k in sorted(self.custom):
            s = copy.deepcopy(self.custom[k])
            s[1] = k.split(":", 1)[1]
            custom.append(s)
        with open(self.custom_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(dumps(hdr + custom) + "\n")


class SymInfo:
    """Pin and geometry information for one flattened symbol."""

    def __init__(self, s):
        self.s = s
        self.lib_id = s[1]
        self.is_power = find(s, "power") is not None
        self.props = {p[1]: p for p in findall(s, "property")}
        self.units = {}
        self.gfx = {}
        for sub in findall(s, "symbol"):
            m = re.match(r"(.*)_(\d+)_(\d+)$", sub[1])
            u, style = int(m.group(2)), int(m.group(3))
            if style == 2:
                continue
            pts = self.gfx.setdefault(u, [])
            for g in sub[2:]:
                if not isinstance(g, list):
                    continue
                if g[0] == "pin":
                    at = find(g, "at")
                    hid = find(g, "hide")
                    self.units.setdefault(u, []).append(dict(
                        num=str(find(g, "number")[1]), name=str(find(g, "name")[1]),
                        type=str(g[1]), x=float(at[1]), y=float(at[2]), ang=int(float(at[3])),
                        length=float(find(g, "length")[1]),
                        hidden=bool(hid) and (len(hid) == 1 or hid[1] == "yes") or "hide" in g[1:4],
                        alts=[str(a[1]) for a in findall(g, "alternate")]))
                elif g[0] == "rectangle":
                    for k in ("start", "end"):
                        p = find(g, k)
                        pts.append((float(p[1]), float(p[2])))
                elif g[0] in ("polyline", "bezier"):
                    for p in findall(find(g, "pts"), "xy"):
                        pts.append((float(p[1]), float(p[2])))
                elif g[0] == "circle":
                    c = find(g, "center")
                    r = float(find(g, "radius")[1])
                    pts += [(float(c[1]) - r, float(c[2]) - r), (float(c[1]) + r, float(c[2]) + r)]
                elif g[0] == "arc":
                    for k in ("start", "mid", "end"):
                        p = find(g, k)
                        pts.append((float(p[1]), float(p[2])))
        self.nunits = max([u for u in self.units if u > 0] or [1])

    def pins(self, unit):
        return self.units.get(0, []) + self.units.get(unit, [])

    def body_pts(self, unit):
        return self.gfx.get(0, []) + self.gfx.get(unit, [])


def xf(px, py, X, Y, rot=0):
    r = math.radians(rot)
    c, s = round(math.cos(r)), round(math.sin(r))
    return (round(X + px * c - py * s, 4), round(Y - (px * s + py * c), 4))


def dir_of(angle):
    """sheet-space unit vector for a lib-space angle."""
    a = math.radians(angle % 360)
    return (round(math.cos(a)), -round(math.sin(a)))


# --------------------------------------------------------------------------
# Netlist model
# --------------------------------------------------------------------------
class Inst:
    def __init__(self, board, sheet, lib_id, ref, value, unit, conns, footprint, fields, afcheck, dnp):
        self.board, self.sheet = board, sheet
        self.lib_id, self.ref, self.value, self.unit = lib_id, ref, value, unit
        self.footprint, self.fields, self.afcheck, self.dnp = footprint, fields, afcheck, dnp
        self.info = board.info(lib_id)
        self.rot = 0
        self.at = (0, 0)
        self.points = {}       # (x,y) lib coords -> {"pins": [...], "net": str|None, "func": str|None}
        for p in self.info.pins(unit):
            key = (p["x"], p["y"])
            self.points.setdefault(key, {"pins": [], "net": None, "func": None})["pins"].append(p)
        for k, v in conns.items():
            self.connect(k, v)

    def _resolve(self, key):
        key = str(key)
        by_num = [p for p in self.info.pins(self.unit) if p["num"] == key]
        if by_num:
            return by_num
        by_name = [p for p in self.info.pins(self.unit) if p["name"] == key]
        if not by_name:
            raise GenError("%s (%s): no pin '%s'" % (self.ref, self.lib_id, key))
        return by_name

    def connect(self, key, val):
        func = None
        if isinstance(val, tuple):
            val, func = val
        for p in self._resolve(key):
            pt = self.points[(p["x"], p["y"])]
            if pt["net"] is not None and pt["net"] != val:
                raise GenError("%s pin %s: connected to both %s and %s" % (self.ref, key, pt["net"], val))
            pt["net"] = val
            if func:
                if self.afcheck and func not in SPECIAL_FUNCS and func not in p["alts"]:
                    raise GenError("%s pin %s (%s): function %s is not an alternate of this pin. Valid: %s"
                                   % (self.ref, p["num"], p["name"], func, ", ".join(p["alts"])))
                pt["func"] = func

    def outward(self, p):
        return (p["ang"] + self.rot + 180) % 360


class Sheet:
    def __init__(self, board, name, title, page):
        self.board, self.name, self.title, self.page = board, name, title, page
        self.file = name + ".kicad_sch"
        self.uuid = uid(board.code, "sheet", name)
        self.groups = []           # [title, [inst, ...]]
        self.notes = []
        self.group("")

    def group(self, title):
        self.groups.append([title, []])

    def note(self, text):
        self.notes.append(text)

    def add(self, lib_id, prefix, value, conns, footprint="", unit=1, ref=None, fields=None,
            afcheck=False, dnp=False):
        return self.board.add(self, lib_id, prefix, value, conns, footprint, unit, ref, fields, afcheck, dnp)


class Board:
    def __init__(self, code, title, symlib, rev="A", company="ecu_modules", comments=()):
        self.code, self.title, self.symlib, self.rev = code, title, symlib, rev
        self.company, self.comments = company, list(comments)
        self.sheets = []
        self.insts = []
        self.refcount = {}
        self._info = {}
        self.single_ok = set()
        self.root_uuid = uid(code, "root")
        self.root_notes = []

    def info(self, lib_id):
        if lib_id not in self._info:
            self._info[lib_id] = SymInfo(self.symlib.get(lib_id))
        return self._info[lib_id]

    def sheet(self, name, title):
        s = Sheet(self, name, title, len(self.sheets) + 2)
        self.sheets.append(s)
        return s

    def next_ref(self, prefix):
        n = self.refcount.get(prefix, 0) + 1
        self.refcount[prefix] = n
        return "%s%d" % (prefix, n)

    def add(self, sheet, lib_id, prefix, value, conns, footprint, unit, ref, fields, afcheck, dnp):
        if ref is None:
            ref = self.next_ref(prefix)
        inst = Inst(self, sheet, lib_id, ref, value, unit, conns, footprint, fields or {}, afcheck, dnp)
        sheet.groups[-1][1].append(inst)
        self.insts.append(inst)
        return ref

    def allow_single(self, *nets):
        self.single_ok.update(nets)

    # ------------------------------------------------------------------ checks
    def nets(self):
        nets = {}
        for i in self.insts:
            for key, pt in i.points.items():
                if pt["net"] and pt["net"] != "NC":
                    nets.setdefault(pt["net"], []).append((i, pt))
        return nets

    def check(self):
        errors = []
        used_mcu = {}
        for i in self.insts:
            for key, pt in i.points.items():
                vis = [p for p in pt["pins"] if not p["hidden"] and p["type"] != "no_connect"]
                if pt["net"] is None and vis:
                    errors.append("%s pin %s (%s) is unconnected" % (i.ref, vis[0]["num"], vis[0]["name"]))
                if i.afcheck and pt["net"] not in (None, "NC"):
                    k = (i.ref, key)
                    used_mcu[k] = pt["net"]
        for net, conns in self.nets().items():
            if len(conns) < 2 and net not in self.single_ok:
                i, pt = conns[0]
                errors.append("net %s has a single connection (%s pin %s)" % (net, i.ref, pt["pins"][0]["num"]))
        if errors:
            raise GenError("board %s:\n  " % self.code + "\n  ".join(errors))

    def add_power_flags(self):
        flagged = []
        for net, conns in sorted(self.nets().items()):
            types = {p["type"] for _, pt in conns for p in pt["pins"]}
            if net in POWER_NETS:
                types.add("power_in")       # drawn with power symbols, whose pins are power inputs
            if "power_in" in types and not ({"power_out"} & types):
                sheet = conns[0][0].sheet
                if not any(g[0] == "Power flags" for g in sheet.groups):
                    sheet.group("Power flags")
                grp = [g for g in sheet.groups if g[0] == "Power flags"][0]
                ref = self.next_ref("#FLG")
                inst = Inst(self, sheet, "power:PWR_FLAG", ref, "PWR_FLAG", 1, {"1": net}, "", {}, False, False)
                grp[1].append(inst)
                self.insts.append(inst)
                flagged.append(net)
        return flagged

    # ------------------------------------------------------------------ output
    def write(self, outdir):
        self.check()
        flags = self.add_power_flags()
        os.makedirs(outdir, exist_ok=True)
        net_sheets = {}
        for net, conns in self.nets().items():
            net_sheets[net] = {i.sheet.name for i, _ in conns}
        self._net_sheets = net_sheets
        self._pwr_count = 0
        for sh in self.sheets:
            self._write_sheet(sh, outdir)
        self._write_root(outdir)
        self._write_project(outdir)
        self._write_reports(outdir)
        return flags

    # labels / power symbols ---------------------------------------------
    def _label_extent(self, net, d):
        if net in POWER_NETS:
            along = 6.0 + (len(net) * CHAR_W if d[0] else 0)
            across = 3.0 if d[0] else max(3.0, len(net) * CHAR_W / 2 + 1)
        else:
            along = len(net) * CHAR_W + (4.0 if self._is_global(net) else 1.5)
            across = 1.6
        return along, across

    def _is_global(self, net):
        return len(self._net_sheets.get(net, ())) > 1

    def _inst_bbox(self, inst):
        """bbox relative to anchor (0,0) in sheet coords."""
        xs, ys = [], []
        for (px, py) in inst.info.body_pts(inst.unit):
            x, y = xf(px, py, 0, 0, inst.rot)
            xs.append(x)
            ys.append(y)
        for (px, py), pt in inst.points.items():
            x, y = xf(px, py, 0, 0, inst.rot)
            xs.append(x)
            ys.append(y)
            if pt["net"] and pt["net"] != "NC":
                d = dir_of(inst.outward(pt["pins"][0]))
                along, across = self._label_extent(pt["net"], d)
                ex, ey = x + d[0] * (STUB + along), y + d[1] * (STUB + along)
                xs += [ex, x + d[1] * across, x - d[1] * across]
                ys += [ey, y + d[0] * across, y - d[0] * across]
        for name in ("Reference", "Value"):
            p = inst.info.props.get(name)
            if p is None or find(p, "at") is None:
                continue
            at = find(p, "at")
            x, y = xf(float(at[1]), float(at[2]), 0, 0, inst.rot)
            txt = inst.ref if name == "Reference" else inst.value
            w = len(txt) * CHAR_W
            if int(float(at[3]) if len(at) > 3 else 0) % 180 == 90:
                ys += [y - w / 2, y + w / 2]
                xs += [x - 1, x + 1]
            else:
                xs += [x - w / 2, x + w / 2]
                ys += [y - 1, y + 1]
        if not xs:
            xs, ys = [0], [0]
        return (min(xs) - 1.27, min(ys) - 1.27, max(xs) + 1.27, max(ys) + 1.27)

    def _layout(self, sh, width):
        x0, y0 = 15.0, 20.0
        y = y0
        placed = []
        for title, insts in sh.groups:
            if not insts:
                continue
            y += 7.0 if title else 0
            title_y = y - 2.5
            x = x0
            row_h = 0
            for inst in insts:
                bb = self._inst_bbox(inst)
                w, h = bb[2] - bb[0], bb[3] - bb[1]
                if x + w > x0 + width and x > x0:
                    x = x0
                    y += row_h + 5.08
                    row_h = 0
                inst.at = (snap(x - bb[0]), snap(y - bb[1]))
                x = inst.at[0] + bb[2] + 5.08
                row_h = max(row_h, inst.at[1] + bb[3] - y)
            placed.append((title, x0, title_y))
            y += row_h + 10.16
        return y, placed

    def _choose_paper(self, sh):
        for name, w, h in PAPERS:
            used_h, placed = self._layout(sh, w - 30)
            if used_h <= h - 45:
                return name, w, h, placed
        name, w, h = PAPERS[-1]
        used_h, placed = self._layout(sh, w - 30)
        return name, w, h, placed

    def _sym_instance(self, inst, sheet_path, lib_id=None, value=None, ref=None, at=None, rot=0,
                      hide_ref=False, hide_val=False, extra_fields=None):
        info = self.info(lib_id or inst.lib_id)
        X, Y = at if at else inst.at
        ref = ref or inst.ref
        value = value if value is not None else inst.value
        key = (ref, inst.unit if inst else 1, X, Y)
        node = [S("symbol"), [S("lib_id"), info.lib_id], [S("at"), X, Y, rot], [S("unit"), inst.unit if inst else 1],
                [S("exclude_from_sim"), S("no")], [S("in_bom"), S("no" if info.is_power else "yes")],
                [S("on_board"), S("no" if info.is_power else "yes")],
                [S("dnp"), S("yes" if inst and inst.dnp else "no")],
                [S("uuid"), uid(self.code, "sym", *key)]]
        fields = [("Reference", ref), ("Value", value),
                  ("Footprint", inst.footprint if inst and inst.footprint else _prop_val(info, "Footprint")),
                  ("Datasheet", _prop_val(info, "Datasheet") or "~"),
                  ("Description", _prop_val(info, "Description"))]
        if inst:
            fields += list(inst.fields.items())
        if extra_fields:
            fields += list(extra_fields.items())
        for n, (fname, fval) in enumerate(fields):
            lp = info.props.get(fname)
            if lp is not None and find(lp, "at") is not None:
                at_ = find(lp, "at")
                px, py = xf(float(at_[1]), float(at_[2]), X, Y, rot)
                ang = 0 if info.is_power else (float(at_[3]) if len(at_) > 3 else 0)
                eff = find(lp, "effects")
                hidden = bool(eff and find(eff, "hide"))
                just = find(eff, "justify") if eff else None
                justify = " ".join(str(j) for j in just[1:]) if just else None
            else:
                px, py, ang, hidden, justify = X, Y, 0, True, None
            if fname not in ("Reference", "Value"):
                hidden = True
            if fname == "Reference" and hide_ref:
                hidden = True
            if fname == "Value" and hide_val:
                hidden = True
            if info.is_power and fname == "Value":
                # text runs along the stub, centred beyond the symbol body, so
                # power symbols on adjacent pins do not overlap. KiCad draws a
                # field at (field angle + symbol rotation).
                d = dir_of((90 if info.lib_id in POWER_UP else 270) + rot)
                dist = 4.5 + len(str(fval)) * CHAR_W / 2
                px, py = round(X + d[0] * dist, 4), round(Y + d[1] * dist, 4)
                shown = 90 if d[1] else 0
                ang = (shown - rot) % 180
                justify = None
            node.append([S("property"), fname, fval, [S("at"), px, py, ang],
                         effects(hide=hidden, justify=justify)])
        for p in info.pins(inst.unit if inst else 1):
            node.append([S("pin"), p["num"], [S("uuid"), uid(self.code, "pin", *key, p["num"])]])
        node.append([S("instances"), [S("project"), self.code,
                                       [S("path"), sheet_path, [S("reference"), ref],
                                        [S("unit"), inst.unit if inst else 1]]]])
        return node

    def _conn_items(self, inst, sheet_path, items, lib_symbols):
        X, Y = inst.at
        for (px, py), pt in sorted(inst.points.items()):
            net = pt["net"]
            if net is None:
                continue
            x, y = xf(px, py, X, Y, inst.rot)
            if net == "NC":
                items.append([S("no_connect"), [S("at"), x, y], [S("uuid"), uid(self.code, "nc", inst.ref, inst.unit, px, py)]])
                continue
            ang = inst.outward(pt["pins"][0])
            d = dir_of(ang)
            ex, ey = round(x + d[0] * STUB, 4), round(y + d[1] * STUB, 4)
            items.append([S("wire"), [S("pts"), [S("xy"), x, y], [S("xy"), ex, ey]],
                          [S("stroke"), [S("width"), 0], [S("type"), S("default")]],
                          [S("uuid"), uid(self.code, "w", inst.ref, inst.unit, px, py)]])
            if net in POWER_NETS:
                lib_id = POWER_SYMBOLS.get(net, "power:VCC")
                up = lib_id in POWER_UP
                # rotation that points the symbol body along d
                want = ang % 360
                base = 90 if up else 270
                rot = (want - base) % 360
                self._pwr_count += 1
                lib_symbols.add(lib_id)
                pin_inst = _FakeInst(1)
                items.append(self._sym_instance(pin_inst, sheet_path, lib_id=lib_id, value=net,
                                                ref="#PWR%03d" % self._pwr_count, at=(ex, ey), rot=rot))
            else:
                lab_ang = ang % 360
                if self._is_global(net):
                    just = "left" if lab_ang in (0, 90) else "right"
                    items.append([S("global_label"), net, [S("shape"), S("bidirectional")],
                                  [S("at"), ex, ey, lab_ang], [S("fields_autoplaced"), S("yes")],
                                  effects(justify=just),
                                  [S("uuid"), uid(self.code, "gl", inst.ref, inst.unit, px, py)],
                                  [S("property"), "Intersheetrefs", "${INTERSHEET_REFS}",
                                   [S("at"), ex, ey, 0], effects(hide=True)]])
                else:
                    just = "left bottom" if lab_ang in (0, 90) else "right bottom"
                    items.append([S("label"), net, [S("at"), ex, ey, lab_ang],
                                  [S("fields_autoplaced"), S("yes")], effects(justify=just),
                                  [S("uuid"), uid(self.code, "l", inst.ref, inst.unit, px, py)]])

    def _header(self, uuid_, paper, page_title):
        tb = [S("title_block"), [S("title"), "%s - %s" % (self.title, page_title)],
              [S("date"), datetime.date.today().isoformat()], [S("rev"), self.rev],
              [S("company"), self.company]]
        for n, c in enumerate(self.comments[:9], 1):
            tb.append([S("comment"), n, c])
        return [S("kicad_sch"), [S("version"), KICAD_SCH_VERSION], [S("generator"), "eeschema"],
                [S("generator_version"), "9.0"], [S("uuid"), uuid_], [S("paper"), paper], tb]

    def _write_sheet(self, sh, outdir):
        paper, w, h, titles = self._choose_paper(sh)
        sheet_path = "/%s/%s" % (self.root_uuid, sh.uuid)
        items = []
        lib_symbols = set()
        for title, insts in sh.groups:
            for inst in insts:
                lib_symbols.add(inst.lib_id)
                items.append(self._sym_instance(inst, sheet_path))
                self._conn_items(inst, sheet_path, items, lib_symbols)
        for title, x, y in titles:
            if title:
                items.append([S("text"), title, [S("exclude_from_sim"), S("no")], [S("at"), x, y, 0],
                              effects(size=2.0, bold=True, justify="left bottom"),
                              [S("uuid"), uid(self.code, "t", sh.name, title)]])
        ny = h - 60
        for n, t in enumerate(sh.notes):
            items.append([S("text"), t, [S("exclude_from_sim"), S("no")], [S("at"), 15, ny + n * 0, 0],
                          effects(justify="left top"), [S("uuid"), uid(self.code, "note", sh.name, n)]])
            ny += 4 * (t.count("\n") + 1) + 3
        doc = self._header(sh.uuid, paper, sh.title)
        doc.append([S("lib_symbols")] + [copy.deepcopy(self.symlib.get(l)) for l in sorted(lib_symbols)])
        doc += items
        doc.append([S("embedded_fonts"), S("no")])
        with open(os.path.join(outdir, sh.file), "w", encoding="utf-8", newline="\n") as f:
            f.write(dumps(doc) + "\n")

    def _write_root(self, outdir):
        items = []
        x, y = 20.0, 30.0
        for n, sh in enumerate(self.sheets):
            sx, sy = x + (n % 4) * 95, y + (n // 4) * 45
            items.append([S("sheet"), [S("at"), sx, sy], [S("size"), 80, 30],
                          [S("exclude_from_sim"), S("no")], [S("in_bom"), S("yes")], [S("on_board"), S("yes")],
                          [S("dnp"), S("no")], [S("fields_autoplaced"), S("yes")],
                          [S("stroke"), [S("width"), 0.1524], [S("type"), S("solid")]],
                          [S("fill"), [S("color"), 0, 0, 0, 0.0]], [S("uuid"), sh.uuid],
                          [S("property"), "Sheetname", sh.title, [S("at"), sx, sy - 0.7116, 0],
                           effects(justify="left bottom")],
                          [S("property"), "Sheetfile", sh.file, [S("at"), sx, sy + 30.5884, 0],
                           effects(justify="left top")],
                          [S("instances"), [S("project"), self.code,
                                            [S("path"), "/" + self.root_uuid, [S("page"), str(sh.page)]]]]])
        ny = y + ((len(self.sheets) + 3) // 4) * 45 + 10
        for n, t in enumerate(self.root_notes):
            items.append([S("text"), t, [S("exclude_from_sim"), S("no")], [S("at"), 20, ny, 0],
                          effects(justify="left top"), [S("uuid"), uid(self.code, "rootnote", n)]])
            ny += 4 * (t.count("\n") + 1) + 4
        doc = self._header(self.root_uuid, "A3", "Overview")
        doc.append([S("lib_symbols")])
        doc += items
        doc.append([S("sheet_instances"), [S("path"), "/", [S("page"), "1"]]])
        doc.append([S("embedded_fonts"), S("no")])
        with open(os.path.join(outdir, self.code + ".kicad_sch"), "w", encoding="utf-8", newline="\n") as f:
            f.write(dumps(doc) + "\n")

    def _write_project(self, outdir):
        pro = {
            "meta": {"filename": self.code + ".kicad_pro", "version": 3},
            "board": {"design_settings": {}},
            "libraries": {"pinned_footprint_libs": [], "pinned_symbol_libs": []},
            "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
            "sheets": [[self.root_uuid, "Root"]] + [[s.uuid, s.title] for s in self.sheets],
            "text_variables": {},
        }
        with open(os.path.join(outdir, self.code + ".kicad_pro"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(pro, f, indent=2)
            f.write("\n")
        with open(os.path.join(outdir, "sym-lib-table"), "w", encoding="utf-8", newline="\n") as f:
            f.write('(sym_lib_table\n  (version 7)\n  (lib (name "ecu_st")(type "KiCad")'
                    '(uri "${KIPRJMOD}/../../lib/symbols/ecu_st.kicad_sym")(options "")'
                    '(descr "ecu_modules custom ST symbols"))\n)\n')

    def _write_reports(self, outdir):
        # BOM
        rows = {}
        for i in self.insts:
            if i.info.is_power:
                continue
            key = (i.value, i.footprint or _prop_val(i.info, "Footprint"), i.lib_id,
                   i.fields.get("MPN", ""), i.fields.get("Manufacturer", ""))
            rows.setdefault(key, set()).add(i.ref)
        with open(os.path.join(outdir, self.code + "_bom.csv"), "w", encoding="utf-8", newline="") as f:
            w = csv.writer(f)
            w.writerow(["Qty", "References", "Value", "Footprint", "Symbol", "MPN", "Manufacturer"])
            for key in sorted(rows, key=lambda k: (k[2], k[0])):
                refs = sorted(rows[key], key=_refkey)
                w.writerow([len(refs), " ".join(refs)] + list(key))
        # netlist
        with open(os.path.join(outdir, self.code + "_netlist.txt"), "w", encoding="utf-8", newline="\n") as f:
            for net, conns in sorted(self.nets().items()):
                pins = sorted({"%s.%s" % (i.ref, "/".join(p["num"] for p in pt["pins"]))
                               for i, pt in conns if not i.info.is_power}, key=_refkey)
                f.write("%-18s %s\n" % (net, " ".join(pins)))
        # MCU pin map
        lines = []
        for i in self.insts:
            if not i.afcheck:
                continue
            lines.append("# %s pin map - %s (%s)\n" % (self.code.upper(), i.ref, i.value))
            lines.append("Generated by hardware/tools/build.py. Do not edit.\n")
            lines.append("| Pin | Name | Net | Function |")
            lines.append("|----:|------|-----|----------|")
            pins = []
            for pt in i.points.values():
                for p in pt["pins"]:
                    pins.append((int(p["num"]) if p["num"].isdigit() else 999, p["num"], p["name"],
                                 pt["net"] or "", pt["func"] or ""))
            for _, num, name, net, func in sorted(pins):
                lines.append("| %s | %s | %s | %s |" % (num, name, net, func))
        if lines:
            docdir = os.path.join(outdir, "..", "..", "..", "docs")
            os.makedirs(docdir, exist_ok=True)
            with open(os.path.join(docdir, "pinmap_%s.md" % self.code), "w", encoding="utf-8", newline="\n") as f:
                f.write("\n".join(lines) + "\n")


class _FakeInst:
    def __init__(self, unit):
        self.unit = unit
        self.footprint = ""
        self.fields = {}
        self.dnp = False


def _prop_val(info, name):
    p = info.props.get(name)
    return str(p[2]) if p is not None else ""


def _refkey(r):
    m = re.match(r"([#A-Za-z_]+)(\d+)(.*)", r)
    return (m.group(1), int(m.group(2)), m.group(3)) if m else (r, 0, "")
