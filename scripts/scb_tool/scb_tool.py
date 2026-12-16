#!/usr/bin/env python3
"""
scb_tool.py - convert C&C Generals / Zero Hour .scb script files
(SkirmishScripts.scb, MultiplayerScripts.scb, WorldBuilder script exports)
to an editable INI-style text file and back.

    python scb_tool.py decode SkirmishScripts.scb MyScripts        (folder, one file per player)
    python scb_tool.py encode MyScripts SkirmishScripts.scb
    python scb_tool.py decode SkirmishScripts.scb all.txt          (everything in one file)
    python scb_tool.py encode all.txt SkirmishScripts.scb
    python scb_tool.py verify SkirmishScripts.scb      (round-trip self test)
    python scb_tool.py check  SkirmishScripts.txt      (look for broken references)
    python scb_tool.py gendb  [--src <GeneralsGameCode root>]
    python scb_tool.py reference [out.txt]             (list of all conditions/actions/team keys)

The binary layout follows the engine/WorldBuilder code in this repo:
  Core/.../DataChunk.cpp (chunk container), GeneralsMD/.../ScriptEngine/Scripts.cpp
  (scripts), Core/.../Map/SidesList.cpp (ScriptsPlayers / ScriptTeams) and
  GeneralsMD/Code/Tools/WorldBuilder/src/ScriptDialog.cpp (export).

scb_templates.json (made by `gendb` from the engine source) supplies names, ids and
readable sentences for every script condition/action.  Re-run `gendb` after you add
new script conditions/actions to the engine.
"""

import argparse
import difflib
import json
import os
import re
import struct
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
DB_PATH = os.path.join(HERE, "scb_templates.json")

# ----------------------------------------------------------------------------
# Default chunk versions (what the current engine / WorldBuilder writes).
# A "Version = N" line is only written to the text file when it differs.
# ----------------------------------------------------------------------------
DEFAULT_VERSION = {
    "PlayerScriptsList": 5,   # K_SCRIPTS_DATA_VERSION_1 (enum continues after 4)
    "ScriptList": 1,
    "ScriptGroup": 2,
    "Script": 2,
    "OrCondition": 1,
    "Condition": 4,
    "ScriptAction": 2,
    "ScriptActionFalse": 2,
    "ScriptsPlayers": 2,
    "ObjectsList": 3,
    "Object": 3,
    "PolygonTriggers": 3,
    "ScriptTeams": 1,
    "WaypointsList": 1,
}

# Parameter::ParameterType (Scripts.h).  Overridden by the db if present.
PARAM_TYPES = [
    "INT", "REAL", "SCRIPT", "TEAM", "COUNTER", "FLAG", "COMPARISON", "WAYPOINT",
    "BOOLEAN", "TRIGGER_AREA", "TEXT_STRING", "SIDE", "SOUND", "SCRIPT_SUBROUTINE",
    "UNIT", "OBJECT_TYPE", "COORD3D", "ANGLE", "TEAM_STATE", "RELATION", "AI_MOOD",
    "DIALOG", "MUSIC", "MOVIE", "WAYPOINT_PATH", "LOCALIZED_TEXT", "BRIDGE",
    "KIND_OF_PARAM", "ATTACK_PRIORITY_SET", "RADAR_EVENT_TYPE", "SPECIAL_POWER",
    "SCIENCE", "UPGRADE", "COMMANDBUTTON_ABILITY", "BOUNDARY", "BUILDABLE",
    "SURFACES_ALLOWED", "SHAKE_INTENSITY", "COMMAND_BUTTON", "FONT_NAME",
    "OBJECT_STATUS", "COMMANDBUTTON_ALL_ABILITIES", "SKIRMISH_WAYPOINT_PATH", "COLOR",
    "EMOTICON", "OBJECT_PANEL_FLAG", "FACTION_NAME", "OBJECT_TYPE_LIST", "REVEALNAME",
    "SCIENCE_AVAILABILITY", "LEFT_OR_RIGHT", "PERCENT",
]

# Which value of a parameter is the "real" one, by type.  The others are written
# only when non-zero/non-empty so nothing is lost.
INT_PARAMS = {"INT", "COMPARISON", "BOOLEAN", "RELATION", "AI_MOOD", "RADAR_EVENT_TYPE",
              "COMMANDBUTTON_ABILITY", "BOUNDARY", "BUILDABLE", "SURFACES_ALLOWED",
              "SHAKE_INTENSITY", "COLOR", "LEFT_OR_RIGHT"}
REAL_PARAMS = {"REAL", "ANGLE", "PERCENT"}
COMPARISONS = ["LESS_THAN", "LESS_EQUAL", "EQUAL", "GREATER_EQUAL", "GREATER", "NOT_EQUAL"]
COMPARISON_TEXT = ["<", "<=", "==", ">=", ">", "!="]

# Dict::DataType
D_BOOL, D_INT, D_REAL, D_ASCII, D_UNICODE = range(5)


class ScbError(Exception):
    pass


# ============================================================================
# Template database
# ============================================================================
class TemplateDB:
    def __init__(self, data=None):
        self.ok = data is not None
        data = data or {}
        self.actions = data.get("actions", {})
        self.conditions = data.get("conditions", {})
        self.keys = data.get("keys", {})
        self.param_types = data.get("paramTypes") or PARAM_TYPES
        self.action_by_id = {v["id"]: k for k, v in self.actions.items()}
        self.condition_by_id = {v["id"]: k for k, v in self.conditions.items()}

    @staticmethod
    def load(path=DB_PATH):
        if os.path.exists(path):
            with open(path, "r", encoding="utf-8") as f:
                return TemplateDB(json.load(f))
        return TemplateDB(None)

    def table(self, is_action):
        return self.actions if is_action else self.conditions

    def name_for_id(self, is_action, tid):
        return (self.action_by_id if is_action else self.condition_by_id).get(tid)

    def ptype_name(self, t):
        if 0 <= t < len(self.param_types):
            return self.param_types[t]
        return "TYPE_%d" % t

    def ptype_id(self, name):
        if name in self.param_types:
            return self.param_types.index(name)
        m = re.match(r"TYPE_(\d+)$", name)
        if m:
            return int(m.group(1))
        raise ScbError("unknown parameter type '%s'" % name)


DB = TemplateDB(None)


# ============================================================================
# Low level binary helpers
# ============================================================================
class Reader:
    def __init__(self, data, pos=0, end=None):
        self.d = data
        self.p = pos
        self.end = len(data) if end is None else end

    def left(self):
        return self.end - self.p

    def take(self, n):
        if self.p + n > self.end:
            raise ScbError("unexpected end of data at offset %d" % self.p)
        b = self.d[self.p:self.p + n]
        self.p += n
        return b

    def u8(self):
        return self.take(1)[0]

    def u16(self):
        return struct.unpack("<H", self.take(2))[0]

    def i32(self):
        return struct.unpack("<i", self.take(4))[0]

    def u32(self):
        return struct.unpack("<I", self.take(4))[0]

    def f32(self):
        return struct.unpack("<f", self.take(4))[0]

    def astr(self):
        n = self.u16()
        return self.take(n).decode("latin-1")

    def ustr(self):
        n = self.u16()
        return self.take(n * 2).decode("utf-16-le", errors="surrogatepass")


class Writer:
    """Mimics DataChunkOutput: ids are allocated on first use, TOC is written first."""

    def __init__(self):
        self.buf = bytearray()
        self.names = []          # allocation order
        self.ids = {}
        self.stack = []

    def alloc(self, name):
        if name not in self.ids:
            self.ids[name] = len(self.names) + 1
            self.names.append(name)
        return self.ids[name]

    def open(self, name, ver):
        cid = self.alloc(name)
        self.buf += struct.pack("<IH", cid, ver)
        self.stack.append(len(self.buf))
        self.buf += struct.pack("<i", 0xFFFF)

    def close(self):
        pos = self.stack.pop()
        size = len(self.buf) - pos - 4
        self.buf[pos:pos + 4] = struct.pack("<i", size)

    def u8(self, v):
        self.buf += struct.pack("<B", v & 0xFF)

    def i32(self, v):
        self.buf += struct.pack("<i", v)

    def u32(self, v):
        self.buf += struct.pack("<I", v)

    def f32(self, v):
        self.buf += struct.pack("<f", v)

    def raw(self, b):
        self.buf += b

    def astr(self, s):
        try:
            b = s.encode("latin-1")
        except UnicodeEncodeError:
            raise ScbError("text %r has characters that can't be stored in an ASCII string" % s)
        if len(b) > 0xFFFF:
            raise ScbError("string too long")
        self.buf += struct.pack("<H", len(b)) + b

    def ustr(self, s):
        b = s.encode("utf-16-le", errors="surrogatepass")
        self.buf += struct.pack("<H", len(b) // 2) + b

    def namekey(self, name):
        self.i32((self.alloc(name) << 8) | D_ASCII)

    def dict(self, d):
        self.buf += struct.pack("<H", len(d))
        for key, t, v in d:
            self.i32((self.alloc(key) << 8) | (t & 0xFF))
            if t == D_BOOL:
                self.u8(1 if v else 0)
            elif t == D_INT:
                self.i32(v)
            elif t == D_REAL:
                self.f32(v)
            elif t == D_ASCII:
                self.astr(v)
            elif t == D_UNICODE:
                self.ustr(v)
            else:
                raise ScbError("bad dict type %d" % t)

    def finish(self):
        out = bytearray(b"CkMp")
        out += struct.pack("<i", len(self.names))
        for name in reversed(self.names):   # engine prepends -> newest first
            b = name.encode("latin-1")
            out += struct.pack("<B", len(b)) + b + struct.pack("<I", self.ids[name])
        return bytes(out + self.buf)


# ----------------------------------------------------------------------------
# Decompression (CompressionManager: "EAR\0"=RefPack, "ZLn\0"=zlib, +4 byte size)
# ----------------------------------------------------------------------------
def refpack_decode(src):
    p = 0
    flags = src[0]
    if src[1] != 0xFB:
        raise ScbError("bad RefPack header")
    p = 2
    size_bytes = 4 if flags & 0x80 else 3
    if flags & 0x01:
        p += size_bytes
    usize = int.from_bytes(src[p:p + size_bytes], "big")
    p += size_bytes
    out = bytearray()
    n = len(src)
    while p < n:
        b0 = src[p]
        if b0 < 0x80:
            b1 = src[p + 1]; p += 2
            plain = b0 & 3
            length = ((b0 & 0x1C) >> 2) + 3
            off = ((b0 & 0x60) << 3) + b1 + 1
        elif b0 < 0xC0:
            b1, b2 = src[p + 1], src[p + 2]; p += 3
            plain = (b1 >> 6) & 3
            length = (b0 & 0x3F) + 4
            off = ((b1 & 0x3F) << 8) + b2 + 1
        elif b0 < 0xE0:
            b1, b2, b3 = src[p + 1], src[p + 2], src[p + 3]; p += 4
            plain = b0 & 3
            length = ((b0 & 0x0C) << 6) + b3 + 5
            off = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1
        elif b0 < 0xFC:
            p += 1
            plain = ((b0 & 0x1F) << 2) + 4
            length = 0
            off = 0
        else:
            p += 1
            plain = b0 & 3
            out += src[p:p + plain]
            break
        out += src[p:p + plain]
        p += plain
        for _ in range(length):
            out.append(out[-off])
    if len(out) != usize:
        raise ScbError("RefPack size mismatch (%d vs %d)" % (len(out), usize))
    return bytes(out)


def maybe_decompress(data):
    tag = data[:4]
    if tag == b"EAR\0":
        return refpack_decode(data[8:]), "RefPack"
    if len(tag) == 4 and tag[:2] == b"ZL" and tag[3] == 0:
        return zlib.decompress(data[8:]), "ZLib"
    if tag in (b"NOX\0", b"EAB\0", b"EAH\0"):
        raise ScbError("compression %r is not supported by this tool" % tag)
    return data, None


# ============================================================================
# Data model
# ============================================================================
class Raw:
    def __init__(self, name, version, data):
        self.name, self.version, self.data = name, version, data


class Param:
    def __init__(self, ptype, i=0, r=0.0, s="", coord=None):
        self.ptype, self.i, self.r, self.s, self.coord = ptype, i, r, s, coord


class Cond:
    """Condition (is_action False) or ScriptAction / ScriptActionFalse."""

    def __init__(self, chunk, version, tid, name, params):
        self.chunk, self.version, self.tid, self.name, self.params = chunk, version, tid, name, params

    @property
    def is_action(self):
        return self.chunk != "Condition"


class OrCond:
    def __init__(self, version, conds):
        self.version, self.conds = version, conds


class Script:
    def __init__(self):
        self.version = DEFAULT_VERSION["Script"]
        self.name = ""
        self.comment = self.ccomment = self.acomment = ""
        self.active, self.oneshot = 1, 0
        self.easy = self.normal = self.hard = 1
        self.subroutine = 0
        self.delay = 0
        self.items = []


class Group:
    def __init__(self):
        self.version = DEFAULT_VERSION["ScriptGroup"]
        self.name = ""
        self.active, self.subroutine = 1, 0
        self.items = []


class ScriptList:
    def __init__(self, version=1):
        self.version = version
        self.items = []


class PlayerScripts:      # PlayerScriptsList chunk
    def __init__(self, version):
        self.version = version
        self.lists = []


class ScriptsPlayers:
    def __init__(self, version):
        self.version = version
        self.read_dicts = 0
        self.names = []
        self.dicts = []


class Objects:
    def __init__(self, version):
        self.version = version
        self.items = []    # dicts with keys version,x,y,z,angle,flags,name,props / Raw


class Triggers:
    def __init__(self, version):
        self.version = version
        self.items = []


class Teams:
    def __init__(self, version):
        self.version = version
        self.teams = []


class Waypoints:
    def __init__(self, version):
        self.version = version
        self.links = []


class ScbFile:
    def __init__(self):
        self.compression = None
        self.chunks = []


# ============================================================================
# Binary -> model
# ============================================================================
def read_dict(r):
    n = r.u16()
    d = []
    for _ in range(n):
        kt = r.i32()
        t = kt & 0xFF
        key = r.toc[kt >> 8]
        if t == D_BOOL:
            v = r.u8()
        elif t == D_INT:
            v = r.i32()
        elif t == D_REAL:
            v = r.f32()
        elif t == D_ASCII:
            v = r.astr()
        elif t == D_UNICODE:
            v = r.ustr()
        else:
            raise ScbError("bad dict type %d" % t)
        d.append((key, t, v))
    return d


def iter_chunks(r, end):
    while r.p < end:
        cid = r.u32()
        ver = r.u16()
        size = r.i32()
        start = r.p
        if size < 0 or start + size > end:
            raise ScbError("corrupt chunk at offset %d" % (start - 10))
        name = r.toc.get(cid, "?%d" % cid)
        yield name, ver, start, start + size
        r.p = start + size


def sub(r, start, end):
    s = Reader(r.d, start, end)
    s.toc = r.toc
    return s


def parse_child(r, name, ver, start, end, parsers):
    """Parse one chunk with the parser for its name; anything unknown or
    unreadable is kept as a Raw blob so the file still round-trips."""
    fn = parsers.get(name)
    if fn is not None:
        try:
            s = sub(r, start, end)
            obj = fn(s, ver)
            if s.p != end:
                raise ScbError("%d unread bytes" % (end - s.p))
            return obj
        except ScbError as e:
            sys.stderr.write("warning: chunk '%s' v%d could not be decoded (%s); kept as raw data\n"
                             % (name, ver, e))
    return Raw(name, ver, bytes(r.d[start:end]))


def p_param(r):
    t = r.i32()
    if DB.ptype_name(t) == "COORD3D":
        return Param(t, coord=(r.f32(), r.f32(), r.f32()))
    return Param(t, r.i32(), r.f32(), r.astr())


def make_cond_parser(chunk, is_action):
    def p(r, ver):
        tid = r.i32()
        name = None
        has_key = ver >= (2 if is_action else 4)
        if has_key:
            kt = r.i32()
            name = r.toc[kt >> 8]
        n = r.i32()
        params = [p_param(r) for _ in range(n)]
        if name is None:
            name = DB.name_for_id(is_action, tid)
        return Cond(chunk, ver, tid, name, params)
    return p


def p_or(r, ver):
    o = OrCond(ver, [])
    for name, v, a, b in iter_chunks(r, r.end):
        o.conds.append(parse_child(r, name, v, a, b, {"Condition": make_cond_parser("Condition", False)}))
    return o


SCRIPT_CHILDREN = {
    "OrCondition": p_or,
    "ScriptAction": make_cond_parser("ScriptAction", True),
    "ScriptActionFalse": make_cond_parser("ScriptActionFalse", True),
}


def p_script(r, ver):
    s = Script()
    s.version = ver
    s.name = r.astr()
    s.comment = r.astr()
    s.ccomment = r.astr()
    s.acomment = r.astr()
    s.active, s.oneshot, s.easy, s.normal, s.hard, s.subroutine = [r.u8() for _ in range(6)]
    s.delay = r.i32() if ver >= 2 else 0
    for name, v, a, b in iter_chunks(r, r.end):
        s.items.append(parse_child(r, name, v, a, b, SCRIPT_CHILDREN))
    return s


def p_group(r, ver):
    g = Group()
    g.version = ver
    g.name = r.astr()
    g.active = r.u8()
    g.subroutine = r.u8() if ver >= 2 else 0
    for name, v, a, b in iter_chunks(r, r.end):
        g.items.append(parse_child(r, name, v, a, b, {"Script": p_script}))
    return g


def p_scriptlist(r, ver):
    sl = ScriptList(ver)
    for name, v, a, b in iter_chunks(r, r.end):
        sl.items.append(parse_child(r, name, v, a, b, {"Script": p_script, "ScriptGroup": p_group}))
    return sl


def p_playerscripts(r, ver):
    ps = PlayerScripts(ver)
    for name, v, a, b in iter_chunks(r, r.end):
        ps.lists.append(parse_child(r, name, v, a, b, {"ScriptList": p_scriptlist}))
    return ps


def p_scriptsplayers(r, ver):
    sp = ScriptsPlayers(ver)
    if ver >= 2:
        sp.read_dicts = r.i32()
    n = r.i32()
    for _ in range(n):
        sp.names.append(r.astr())
        sp.dicts.append(read_dict(r) if sp.read_dicts else None)
    return sp


def p_object(r, ver):
    if ver != 3:
        raise ScbError("unsupported Object version")
    return {"version": ver, "x": r.f32(), "y": r.f32(), "z": r.f32(), "angle": r.f32(),
            "flags": r.i32(), "name": r.astr(), "props": read_dict(r)}


def p_objects(r, ver):
    o = Objects(ver)
    for name, v, a, b in iter_chunks(r, r.end):
        o.items.append(parse_child(r, name, v, a, b, {"Object": p_object}))
    return o


def p_triggers(r, ver):
    if ver != 3:
        raise ScbError("unsupported PolygonTriggers version")
    t = Triggers(ver)
    for _ in range(r.i32()):
        tr = {"name": r.astr(), "id": r.i32(), "water": r.u8(), "river": r.u8(),
              "riverStart": r.i32()}
        tr["points"] = [(r.i32(), r.i32(), r.i32()) for _ in range(r.i32())]
        t.items.append(tr)
    return t


def p_teams(r, ver):
    t = Teams(ver)
    while r.p < r.end:
        t.teams.append(read_dict(r))
    return t


def p_waypoints(r, ver):
    w = Waypoints(ver)
    for _ in range(r.i32()):
        w.links.append((r.i32(), r.i32()))
    return w


TOP_PARSERS = {
    "PlayerScriptsList": p_playerscripts,
    "ScriptsPlayers": p_scriptsplayers,
    "ObjectsList": p_objects,
    "PolygonTriggers": p_triggers,
    "ScriptTeams": p_teams,
    "WaypointsList": p_waypoints,
}


def read_scb(data):
    f = ScbFile()
    data, f.compression = maybe_decompress(data)
    r = Reader(data)
    r.toc = {}
    if data[:4] != b"CkMp":
        raise ScbError("not a chunk file (missing CkMp header)")
    r.p = 4
    for _ in range(r.i32()):
        n = r.u8()
        name = r.take(n).decode("latin-1")
        r.toc[r.u32()] = name
    for name, v, a, b in iter_chunks(r, len(data)):
        f.chunks.append(parse_child(r, name, v, a, b, TOP_PARSERS))
    return f


# ============================================================================
# Model -> binary
# ============================================================================
def w_param(w, p):
    w.i32(p.ptype)
    if DB.ptype_name(p.ptype) == "COORD3D":
        x, y, z = p.coord or (0.0, 0.0, 0.0)
        w.f32(x); w.f32(y); w.f32(z)
    else:
        w.i32(p.i); w.f32(p.r); w.astr(p.s)


def w_item(w, it):
    if isinstance(it, Raw):
        w.open(it.name, it.version); w.raw(it.data); w.close()
    elif isinstance(it, Cond):
        w.open(it.chunk, it.version)
        w.i32(it.tid)
        if it.version >= (2 if it.is_action else 4):
            w.namekey(it.name)
        w.i32(len(it.params))
        for p in it.params:
            w_param(w, p)
        w.close()
    elif isinstance(it, OrCond):
        w.open("OrCondition", it.version)
        for c in it.conds:
            w_item(w, c)
        w.close()
    elif isinstance(it, Script):
        w.open("Script", it.version)
        for s in (it.name, it.comment, it.ccomment, it.acomment):
            w.astr(s)
        for b in (it.active, it.oneshot, it.easy, it.normal, it.hard, it.subroutine):
            w.u8(b)
        if it.version >= 2:
            w.i32(it.delay)
        for c in it.items:
            w_item(w, c)
        w.close()
    elif isinstance(it, Group):
        w.open("ScriptGroup", it.version)
        w.astr(it.name); w.u8(it.active)
        if it.version >= 2:
            w.u8(it.subroutine)
        for c in it.items:
            w_item(w, c)
        w.close()
    elif isinstance(it, ScriptList):
        w.open("ScriptList", it.version)
        for c in it.items:
            w_item(w, c)
        w.close()
    elif isinstance(it, PlayerScripts):
        w.open("PlayerScriptsList", it.version)
        for c in it.lists:
            w_item(w, c)
        w.close()
    elif isinstance(it, ScriptsPlayers):
        w.open("ScriptsPlayers", it.version)
        if it.version >= 2:
            w.i32(it.read_dicts)
        w.i32(len(it.names))
        for n, d in zip(it.names, it.dicts):
            w.astr(n)
            if it.read_dicts:
                w.dict(d or [])
        w.close()
    elif isinstance(it, Objects):
        w.open("ObjectsList", it.version)
        for o in it.items:
            if isinstance(o, Raw):
                w_item(w, o)
                continue
            w.open("Object", o["version"])
            for k in ("x", "y", "z", "angle"):
                w.f32(o[k])
            w.i32(o["flags"]); w.astr(o["name"]); w.dict(o["props"])
            w.close()
        w.close()
    elif isinstance(it, Triggers):
        w.open("PolygonTriggers", it.version)
        w.i32(len(it.items))
        for t in it.items:
            w.astr(t["name"]); w.i32(t["id"]); w.u8(t["water"]); w.u8(t["river"])
            w.i32(t["riverStart"]); w.i32(len(t["points"]))
            for pt in t["points"]:
                for c in pt:
                    w.i32(c)
        w.close()
    elif isinstance(it, Teams):
        w.open("ScriptTeams", it.version)
        for d in it.teams:
            w.dict(d)
        w.close()
    elif isinstance(it, Waypoints):
        w.open("WaypointsList", it.version)
        w.i32(len(it.links))
        for a, b in it.links:
            w.i32(a); w.i32(b)
        w.close()
    else:
        raise ScbError("internal: can't write %r" % it)


def write_scb(f):
    w = Writer()
    for c in f.chunks:
        w_item(w, c)
    return w.finish()


# ============================================================================
# Model -> text
# ============================================================================
def fmt_real(v):
    if v != v:
        return "nan"
    if v in (float("inf"), float("-inf")):
        return "inf" if v > 0 else "-inf"
    want = struct.pack("<f", v)
    for prec in range(1, 10):
        s = "%.*g" % (prec, v)
        if struct.pack("<f", float(s)) == want:
            break
    if not any(c in s for c in ".en"):
        s += ".0"
    return s


def q(s, prefix=""):
    out = []
    for ch in s:
        o = ord(ch)
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif o < 0x20 or o == 0x7F:
            out.append("\\x%02x" % o)
        elif prefix and 0xD800 <= o <= 0xDFFF:
            out.append("\\u%04x" % o)
        else:
            out.append(ch)
    return '%s"%s"' % (prefix, "".join(out))


def yn(v):
    if v in (0, 1):
        return "Yes" if v else "No"
    return str(v)          # odd byte value - kept as a number so nothing is lost


def fmt_coord(c):
    return "(%s, %s, %s)" % tuple(fmt_real(x) if isinstance(x, float) else str(x) for x in c)


class Out:
    def __init__(self):
        self.lines = []
        self.ind = 0

    def __call__(self, s="", comment=None):
        line = ("  " * self.ind + s) if s else ""
        if comment:
            comment = comment.replace("\n", " ").replace("\r", " ")
            line = (line.ljust(48) + " ; " + comment) if s else ("  " * self.ind + "; " + comment)
        self.lines.append(line.rstrip())

    def block(self, head, comment=None):
        self(head, comment)
        self.ind += 1

    def end(self):
        self.ind -= 1
        self("End")


def fmt_dict_value(t, v):
    if t == D_BOOL:
        return yn(v) if v in (0, 1) else "Byte(%d)" % v
    if t == D_INT:
        return str(v)
    if t == D_REAL:
        return fmt_real(v)
    if t == D_ASCII:
        return q(v)
    return q(v, "U")


def emit_dict(o, d, glossary=False):
    for key, t, v in d:
        note = None
        if glossary and key in DB.keys:
            note = DB.keys[key].get("usage")
        o("%s = %s" % (key, fmt_dict_value(t, v)), note)


def param_value_text(p):
    """Primary value + extras, as written in the text file."""
    tn = DB.ptype_name(p.ptype)
    extras = []
    if tn == "COORD3D":
        return fmt_coord(p.coord or (0.0, 0.0, 0.0))
    if tn == "COMPARISON" and 0 <= p.i < len(COMPARISONS):
        main = COMPARISONS[p.i]
    elif tn == "BOOLEAN" and p.i in (0, 1):
        main = yn(p.i)
    elif tn in INT_PARAMS:
        main = str(p.i)
    elif tn in REAL_PARAMS:
        main = fmt_real(p.r)
    else:
        main = q(p.s)
    if tn not in INT_PARAMS and p.i != 0:
        extras.append("Int = %d" % p.i)
    if tn not in REAL_PARAMS and (p.r != 0.0 or struct.pack("<f", p.r) != b"\0\0\0\0"):
        extras.append("Real = %s" % fmt_real(p.r))
    if (tn in INT_PARAMS or tn in REAL_PARAMS) and p.s:
        extras.append("String = %s" % q(p.s))
    return "  ".join([main] + extras)


def param_display(p):
    tn = DB.ptype_name(p.ptype)
    if tn == "COORD3D":
        return fmt_coord(p.coord or (0, 0, 0))
    if tn == "COMPARISON" and 0 <= p.i < len(COMPARISONS):
        return COMPARISON_TEXT[p.i]
    if tn == "BOOLEAN":
        return "TRUE" if p.i else "FALSE"
    if tn in INT_PARAMS:
        return str(p.i)
    if tn in REAL_PARAMS:
        return fmt_real(p.r)
    return p.s if p.s else "???"


def sentence(c):
    """Fill the WorldBuilder description of a condition/action with its values."""
    if not c.name:
        return None
    t = DB.table(c.is_action).get(c.name)
    if not t:
        return None
    strs = t.get("strings") or []
    if not strs:
        return t.get("ui")
    out = []
    for i, s in enumerate(strs):
        out.append(s)
        if i < len(c.params):
            out.append("<%s>" % param_display(c.params[i]))
    s = "".join(out).strip()
    return re.sub(r"\s+", " ", s)


def emit_cond(o, c, keyword):
    if isinstance(c, Raw):
        emit_raw(o, c)
        return
    name = c.name or "UNKNOWN"
    head = "%s %s" % (keyword, name)
    dbid = None
    if c.name:
        t = DB.table(c.is_action).get(c.name)
        dbid = t["id"] if t else None
    if dbid != c.tid:
        head += "  Id = %d" % c.tid
    o.block(head, sentence(c))
    if c.version != DEFAULT_VERSION[c.chunk]:
        o("Version = %d" % c.version)
    for p in c.params:
        o("%s = %s" % (DB.ptype_name(p.ptype), param_value_text(p)))
    o.end()


def emit_raw(o, r):
    o.block("RawChunk %s" % q(r.name), "not understood by scb_tool - kept unchanged")
    o("Version = %d" % r.version)
    o('Data = "%s"' % r.data.hex())
    o.end()


def emit_script(o, s):
    if isinstance(s, Raw):
        emit_raw(o, s)
        return
    o.block("Script %s" % q(s.name))
    if s.version != DEFAULT_VERSION["Script"]:
        o("Version = %d" % s.version)
    # only settings that differ from the defaults are written
    if s.comment:
        o("Comment = %s" % q(s.comment))
    if s.ccomment:
        o("ConditionComment = %s" % q(s.ccomment))
    if s.acomment:
        o("ActionComment = %s" % q(s.acomment))
    if s.active != 1:
        o("Active = %s" % yn(s.active))
    if s.oneshot:
        o("OneShot = %s" % yn(s.oneshot), "deactivates itself after running once")
    if (s.easy, s.normal, s.hard) != (1, 1, 1):
        o("Easy = %s" % yn(s.easy))
        o("Normal = %s" % yn(s.normal))
        o("Hard = %s" % yn(s.hard))
    if s.subroutine:
        o("Subroutine = %s" % yn(s.subroutine), "only runs when called")
    if s.delay:
        o("EvaluateEvery = %d" % s.delay, "seconds between checks")
    for it in s.items:
        if isinstance(it, OrCond):
            o.block("If", "true when ALL conditions in this block are true")
            if it.version != DEFAULT_VERSION["OrCondition"]:
                o("Version = %d" % it.version)
            for c in it.conds:
                emit_cond(o, c, "Condition")
            o.end()
        elif isinstance(it, Cond):
            emit_cond(o, it, "Action" if it.chunk == "ScriptAction" else "ElseAction")
        else:
            emit_raw(o, it)
    o.end()


def emit_scriptlist_items(o, sl):
    for it in sl.items:
        if isinstance(it, Group):
            o.block("Group %s" % q(it.name))
            if it.version != DEFAULT_VERSION["ScriptGroup"]:
                o("Version = %d" % it.version)
            if it.active != 1:
                o("Active = %s" % yn(it.active))
            if it.subroutine:
                o("Subroutine = %s" % yn(it.subroutine))
            for s in it.items:
                emit_script(o, s)
            o.end()
        else:
            emit_script(o, it)


HEADER = """\
; ============================================================================
;  Decoded by scb_tool.py from {src}
; ----------------------------------------------------------------------------
;  Format notes
;   - Everything after ';' is a comment and is ignored (also the sentences that
;     scb_tool writes next to conditions/actions - they're just for reading).
;   - Blocks end with "End".  Strings use "double quotes"; U"..." is a Unicode
;     string.  Yes/No are booleans.  In Team blocks a number with a '.' is a
;     Real, without one an Int - keep it the same type as the original.
;   - Script: the actions run when ANY "If" block is true; an "If" block is true
;     when ALL its conditions are true.  No "If" block at all = never true.
;     "ElseAction"s run when the conditions are false.
;   - Script settings are only listed when they differ from the default:
;       Active = Yes, OneShot = No, Easy/Normal/Hard = Yes, Subroutine = No,
;       EvaluateEvery = 0 (check every frame), Comment = ""
;   - Condition/Action parameters are listed in order, one per line, as
;     TYPE = value.  The order and types must match the template - see
;     scb_reference.txt for every condition/action and its parameters.
;   - teamOwner must be a Player name, otherwise the game ignores the team.
;     Unit types are object names from the INI.
; ============================================================================
"""

FOLDER_INDEX_HEADER = """\
; ============================================================================
;  scb_tool folder index - decoded from {src}
;  Build the .scb again with:   python scb_tool.py encode <this folder> <out.scb>
; ----------------------------------------------------------------------------
;  Each player has its own file with its scripts AND the teams it owns.
;  This file holds the rest: the player order, the order teams are stored in
;  the .scb, and map data that SkirmishScripts normally doesn't use.
;   - To add a team: put a Team block in the owner's player file (inside its
;     ScriptTeams block). It doesn't need an Order line here; new teams are
;     stored after the listed ones.
;   - To remove a team: delete its Team block. A leftover Order line is ignored.
;   - Don't rename/reorder the PlayerFile lines unless you know you want to:
;     the player order is what links each script list to its player.
; ============================================================================
"""


def player_lists(f):
    """[(index, name, has_name, has_scripts, side_dict, scriptlist)] in file order."""
    ps = next((c for c in f.chunks if isinstance(c, PlayerScripts)), None)
    sp = next((c for c in f.chunks if isinstance(c, ScriptsPlayers)), None)
    names = sp.names if sp else []
    dicts = sp.dicts if sp else []
    lists = ps.lists if ps else []
    out = []
    for i in range(max(len(lists), len(names))):
        out.append((i, names[i] if i < len(names) else "", i < len(names), i < len(lists),
                    dicts[i] if i < len(dicts) else None, lists[i] if i < len(lists) else None))
    return out


def emit_player(o, pl):
    i, name, has_name, has_scripts, d, sl = pl
    o.block("Player %s" % q(name), "player %d" % i)
    if not has_name:
        o("HasName = No")
    if not has_scripts:
        o("HasScripts = No")
    if d is not None:
        o.block("SideProperties")
        emit_dict(o, d)
        o.end()
    if sl is not None:
        if isinstance(sl, Raw):
            emit_raw(o, sl)
        else:
            if sl.version != DEFAULT_VERSION["ScriptList"]:
                o("Version = %d" % sl.version)
            emit_scriptlist_items(o, sl)
    o.end()


def team_name(d):
    return next((v for k, t, v in d if k == "teamName"), "")


def team_get(d, key, default=None):
    return next((v for k, t, v in d if k == key), default)


def emit_team(o, d):
    o()
    o.block("Team", team_name(d))
    emit_dict(o, d, glossary=True)
    o.end()


def emit_chunk(o, c, f, player_files=None, team_order=None):
    """One top-level chunk.  In folder mode player_files / team_order are given and
    the players/teams are written as references instead of inline."""
    if isinstance(c, PlayerScripts):
        o.block("PlayerScriptsList", "one Player per script owner, in order")
        if c.version != DEFAULT_VERSION["PlayerScriptsList"]:
            o("Version = %d" % c.version)
        if player_files is not None:
            for fn in player_files:
                o("PlayerFile = %s" % q(fn))
        else:
            for pl in player_lists(f):
                o()
                emit_player(o, pl)
        o.end()
    elif isinstance(c, ScriptsPlayers):
        o.block("ScriptsPlayers", "player names are taken from the Player blocks")
        if c.version != DEFAULT_VERSION["ScriptsPlayers"]:
            o("Version = %d" % c.version)
        o("ExportSideProperties = %s" % yn(c.read_dicts))
        if not any(isinstance(x, PlayerScripts) for x in f.chunks):
            for n in c.names:
                o("Name = %s" % q(n))
        o.end()
    elif isinstance(c, Objects):
        o.block("ObjectsList")
        if c.version != DEFAULT_VERSION["ObjectsList"]:
            o("Version = %d" % c.version)
        for ob in c.items:
            if isinstance(ob, Raw):
                emit_raw(o, ob)
                continue
            o.block("Object %s" % q(ob["name"]))
            o("Position = %s" % fmt_coord((ob["x"], ob["y"], ob["z"])))
            o("Angle = %s" % fmt_real(ob["angle"]))
            o("Flags = %d" % ob["flags"])
            o.block("Properties")
            emit_dict(o, ob["props"])
            o.end()
            o.end()
        o.end()
    elif isinstance(c, Triggers):
        o.block("PolygonTriggers")
        for t in c.items:
            o.block("Trigger %s" % q(t["name"]))
            o("ID = %d" % t["id"])
            o("IsWater = %s" % yn(t["water"]))
            o("IsRiver = %s" % yn(t["river"]))
            o("RiverStart = %d" % t["riverStart"])
            for pt in t["points"]:
                o("Point = (%d, %d, %d)" % pt)
            o.end()
        o.end()
    elif isinstance(c, Teams):
        o.block("ScriptTeams", "AI team templates")
        if c.version != DEFAULT_VERSION["ScriptTeams"]:
            o("Version = %d" % c.version)
        if team_order is not None:
            extra, order = team_order
            for fn in extra:
                o("TeamFile = %s" % q(fn))
            o("; the order teams are stored in the .scb (the teams themselves are in the player files)")
            for n in order:
                o("Order = %s" % q(n))
        else:
            for d in c.teams:
                emit_team(o, d)
        o.end()
    elif isinstance(c, Waypoints):
        o.block("WaypointsList")
        for a, b in c.links:
            o("Link = %d %d" % (a, b))
        o.end()
    else:
        emit_raw(o, c)
    o()


def emit_file_info(o, f):
    o.block("SCBFile")
    o("Compression = %s" % (f.compression or "None"),
      "info only - encode always writes an uncompressed file (the game reads both)")
    o.end()
    o()


def to_text(f, src="?"):
    o = Out()
    o.lines.extend(HEADER.format(src=src).splitlines())
    o()
    emit_file_info(o, f)
    for c in f.chunks:
        emit_chunk(o, c, f)
    return "\n".join(o.lines) + "\n"


# ----------------------------------------------------------------------------
# Folder mode: one file per player (its scripts + the teams it owns) + _index.txt
# ----------------------------------------------------------------------------
INDEX_NAME = "_index.txt"
OTHER_TEAMS_NAME = "_other_teams.txt"


def safe_name(s):
    s = re.sub(r"[^A-Za-z0-9_.-]+", "_", s).strip("._")
    return s or "unnamed"


def count_scripts(items):
    n = 0
    for it in items:
        if isinstance(it, Group):
            n += count_scripts(it.items)
        elif isinstance(it, Script):
            n += 1
    return n


def team_summary(d):
    units = []
    for i in range(1, 8):
        ut = team_get(d, "teamUnitType%d" % i)
        if ut:
            units.append("%s-%s %s" % (team_get(d, "teamUnitMinCount%d" % i, 0),
                                       team_get(d, "teamUnitMaxCount%d" % i, 0), ut))
    pri = team_get(d, "teamProductionPriority")
    s = team_name(d)
    if pri is not None:
        s += "  [priority %s]" % pri
    if units:
        s += "  " + ", ".join(units)
    return s


def player_contents(o, pl, teams):
    i, name, has_name, has_scripts, d, sl = pl
    o("; " + "=" * 76)
    o("; Player %d: %s" % (i, name or "(no name)"))
    o("; " + "=" * 76)
    if isinstance(sl, ScriptList):
        top = [it for it in sl.items if isinstance(it, Script)]
        groups = [it for it in sl.items if isinstance(it, Group)]
        o("; Scripts: %d" % count_scripts(sl.items))
        if top:
            o(";   %-50s %3d scripts" % ("(not in a group)", len(top)))
        for g in groups:
            o(";   %-50s %3d scripts%s" % (g.name, count_scripts(g.items),
                                         "" if g.active else "  (inactive)"))
    o("; Teams: %d" % len(teams))
    for t in teams:
        o(";   " + team_summary(t))
    o("; " + "=" * 76)
    o()


def to_folder(f, src, outdir):
    os.makedirs(outdir, exist_ok=True)
    players = player_lists(f)
    tm = next((c for c in f.chunks if isinstance(c, Teams)), None)
    all_teams = tm.teams if tm else []
    names = [pl[1] for pl in players if pl[2]]

    by_owner = {}
    other = []
    for d in all_teams:
        own = team_get(d, "teamOwner")
        if own in names:
            by_owner.setdefault(own, []).append(d)
        else:
            other.append(d)

    written = []
    player_files = []
    used = set()
    for pl in players:
        fn = "%02d_%s.txt" % (pl[0] + 1, safe_name(pl[1]))
        while fn.lower() in used:
            fn = fn[:-4] + "_.txt"
        used.add(fn.lower())
        player_files.append(fn)
        # a name used by two players: teams go to the first one
        teams = by_owner.pop(pl[1], []) if pl[2] else []
        o = Out()
        o.lines.extend(HEADER.format(src=src).splitlines())
        o()
        player_contents(o, pl, teams)
        emit_player(o, pl)
        if teams:
            o()
            o.block("ScriptTeams", "teams owned by %s" % pl[1])
            for d in teams:
                emit_team(o, d)
            o.end()
        write_text(os.path.join(outdir, fn), o)
        written.append(fn)

    extra = []
    if other:
        o = Out()
        o.lines.extend(HEADER.format(src=src).splitlines())
        o()
        o("; Teams whose teamOwner is not one of the players (the game skips these)")
        o()
        o.block("ScriptTeams")
        for d in other:
            emit_team(o, d)
        o.end()
        write_text(os.path.join(outdir, OTHER_TEAMS_NAME), o)
        written.append(OTHER_TEAMS_NAME)
        extra.append(OTHER_TEAMS_NAME)

    o = Out()
    o.lines.extend(FOLDER_INDEX_HEADER.format(src=src).splitlines())
    o()
    emit_file_info(o, f)
    for c in f.chunks:
        emit_chunk(o, c, f, player_files=player_files,
                   team_order=(extra, [team_name(d) for d in all_teams]))
    write_text(os.path.join(outdir, INDEX_NAME), o)
    written.insert(0, INDEX_NAME)
    return written


def write_text(path, o):
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("\n".join(o.lines) + "\n")


# ============================================================================
# Text -> model
# ============================================================================
TOKEN_RE = re.compile(r'''\s*(?:
    (?P<str>U?"(?:[^"\\]|\\.)*")
  | (?P<coord>\([^)]*\))
  | (?P<eq>=)
  | (?P<semi>;)
  | (?P<word>[^\s=;"()]+)
)''', re.X)


def unq(tok):
    uni = tok.startswith("U")
    body = tok[2:-1] if uni else tok[1:-1]
    out = []
    i = 0
    while i < len(body):
        ch = body[i]
        if ch == "\\" and i + 1 < len(body):
            n = body[i + 1]
            if n == "n":
                out.append("\n"); i += 2
            elif n == "r":
                out.append("\r"); i += 2
            elif n == "t":
                out.append("\t"); i += 2
            elif n == "x":
                out.append(chr(int(body[i + 2:i + 4], 16))); i += 4
            elif n == "u":
                out.append(chr(int(body[i + 2:i + 6], 16))); i += 6
            else:
                out.append(n); i += 2
        else:
            out.append(ch); i += 1
    return "".join(out), uni


class Line:
    def __init__(self, no, toks, fname="text"):
        self.no, self.toks, self.fname = no, toks, fname

    def err(self, msg):
        return ScbError("%s line %d: %s" % (self.fname, self.no, msg))


def tokenize(text, fname="text"):
    lines = []
    for no, raw in enumerate(text.splitlines(), 1):
        toks = []
        pos = 0
        s = raw.rstrip()
        while pos < len(s):
            m = TOKEN_RE.match(s, pos)
            if not m or m.end() == pos:
                if s[pos:].strip() == "":
                    break
                raise ScbError("%s line %d: can't read '%s'" % (fname, no, s[pos:]))
            pos = m.end()
            kind = m.lastgroup
            if kind == "semi":
                break
            toks.append((kind, m.group(kind)))
        if toks:
            lines.append(Line(no, toks, fname))
    return lines


class Parser:
    def __init__(self, text, fname="text"):
        self.fname = fname
        self.lines = tokenize(text, fname)
        self.i = 0

    def peek(self):
        return self.lines[self.i] if self.i < len(self.lines) else None

    def next(self):
        l = self.peek()
        if l is None:
            raise ScbError("%s: unexpected end of file (missing End?)" % self.fname)
        self.i += 1
        return l

    def block_lines(self):
        """Yield the lines inside a block until its End (End is consumed)."""
        while True:
            l = self.next()
            if l.toks[0] == ("word", "End"):
                return
            yield l


def head_word(l):
    k, v = l.toks[0]
    if k != "word":
        raise l.err("expected a keyword")
    return v


def kv(l):
    if len(l.toks) < 3 or l.toks[1][0] != "eq":
        raise l.err("expected 'Name = value'")
    return l.toks[0][1], l.toks[2:]


def v_int(l, toks):
    try:
        return int(toks[0][1], 0)
    except (ValueError, IndexError):
        raise l.err("expected a whole number")


def v_real(l, toks):
    try:
        return float(toks[0][1])
    except (ValueError, IndexError):
        raise l.err("expected a number")


def v_bool(l, toks):
    w = toks[0][1].lower() if toks else ""
    if w in ("yes", "true", "1"):
        return 1
    if w in ("no", "false", "0"):
        return 0
    if w.isdigit() and int(w) < 256:
        return int(w)
    raise l.err("expected Yes or No")


def v_str(l, toks):
    if not toks or toks[0][0] != "str":
        raise l.err('expected a "quoted string"')
    return unq(toks[0][1])[0]


def v_coord(l, toks, conv=float):
    if not toks or toks[0][0] != "coord":
        raise l.err("expected (x, y, z)")
    parts = [p.strip() for p in toks[0][1][1:-1].split(",")]
    if len(parts) != 3:
        raise l.err("expected three numbers in (x, y, z)")
    try:
        return tuple(conv(p) if conv is float else int(p, 0) for p in parts)
    except ValueError:
        raise l.err("bad number in (x, y, z)")


def parse_dict_value(l, toks):
    if not toks:
        raise l.err("missing value")
    k, v = toks[0]
    if k == "str":
        s, uni = unq(v)
        return (D_UNICODE if uni else D_ASCII), s
    if k == "word":
        lw = v.lower()
        if lw in ("yes", "true"):
            return D_BOOL, 1
        if lw in ("no", "false"):
            return D_BOOL, 0
        m = re.match(r"Byte\((\d+)\)$", v)
        if m:
            return D_BOOL, int(m.group(1))
        if re.match(r"^[+-]?\d+$", v):
            return D_INT, int(v)
        try:
            return D_REAL, float(v)
        except ValueError:
            pass
    raise l.err("can't understand value '%s' (strings need quotes)" % v)


def parse_dict(p):
    d = []
    for l in p.block_lines():
        key, toks = kv(l)
        t, v = parse_dict_value(l, toks)
        d.append((key, t, v))
    return d


def parse_raw(p, l):
    name = v_str(l, l.toks[1:])
    ver, data = 1, b""
    for il in p.block_lines():
        k, toks = kv(il)
        if k == "Version":
            ver = v_int(il, toks)
        elif k == "Data":
            data = bytes.fromhex(v_str(il, toks))
        else:
            raise il.err("unknown RawChunk property '%s'" % k)
    return Raw(name, ver, data)


def parse_param(l, tname, toks):
    try:
        ptype = DB.ptype_id(tname)
    except ScbError as e:
        raise l.err(str(e))
    p = Param(ptype)
    if not toks:
        raise l.err("parameter %s has no value" % tname)
    rest = toks[1:]
    k, v = toks[0]
    if tname == "COORD3D":
        p.coord = v_coord(l, toks)
    elif tname == "COMPARISON" and k == "word" and v in COMPARISONS:
        p.i = COMPARISONS.index(v)
    elif tname == "BOOLEAN" and k == "word" and v.lower() in ("yes", "no", "true", "false"):
        p.i = 1 if v.lower() in ("yes", "true") else 0
    elif tname in INT_PARAMS:
        p.i = v_int(l, toks)
    elif tname in REAL_PARAMS:
        p.r = v_real(l, toks)
    else:
        p.s = v_str(l, toks)
    # extras:  Int = n  Real = r  String = "s"
    j = 0
    while j < len(rest):
        name = rest[j][1]
        if j + 2 >= len(rest) or rest[j + 1][0] != "eq":
            raise l.err("expected Int = / Real = / String = after the value")
        val = rest[j + 2:j + 3]
        if name == "Int":
            p.i = v_int(l, val)
        elif name == "Real":
            p.r = v_real(l, val)
        elif name == "String":
            p.s = v_str(l, val)
        else:
            raise l.err("unknown extra '%s'" % name)
        j += 3
    return p


def parse_cond(p, l, chunk):
    is_action = chunk != "Condition"
    toks = l.toks[1:]
    if not toks or toks[0][0] != "word":
        raise l.err("missing condition/action name")
    name = toks[0][1]
    tid = None
    if len(toks) >= 4 and toks[1] == ("word", "Id") and toks[2][0] == "eq":
        tid = v_int(l, toks[3:])
    t = DB.table(is_action).get(name)
    if tid is None:
        if not t:
            what = "action" if is_action else "condition"
            if not DB.ok:
                raise l.err("no scb_templates.json - run 'gendb' first, or give an Id")
            raise l.err("unknown %s '%s' (see scb_reference.txt)" % (what, name))
        tid = t["id"]
    c = Cond(chunk, DEFAULT_VERSION[chunk], tid, name, [])
    for il in p.block_lines():
        k, vt = kv(il)
        if k == "Version":
            c.version = v_int(il, vt)
        else:
            c.params.append(parse_param(il, k, vt))
    c._line = "%s line %d" % (l.fname, l.no)
    return c


def parse_script(p, l):
    s = Script()
    s.name = v_str(l, l.toks[1:])
    s._line = "%s line %d" % (l.fname, l.no)
    flags = {"Active": "active", "OneShot": "oneshot", "Easy": "easy", "Normal": "normal",
             "Hard": "hard", "Subroutine": "subroutine"}
    for il in p.block_lines():
        w = head_word(il)
        if w == "If":
            o = OrCond(DEFAULT_VERSION["OrCondition"], [])
            for cl in p.block_lines():
                cw = head_word(cl)
                if cw == "Condition":
                    o.conds.append(parse_cond(p, cl, "Condition"))
                elif cw == "Version":
                    o.version = v_int(cl, kv(cl)[1])
                elif cw == "RawChunk":
                    o.conds.append(parse_raw(p, cl))
                else:
                    raise cl.err("expected Condition inside If, got '%s'" % cw)
            s.items.append(o)
        elif w == "Action":
            s.items.append(parse_cond(p, il, "ScriptAction"))
        elif w == "ElseAction":
            s.items.append(parse_cond(p, il, "ScriptActionFalse"))
        elif w == "RawChunk":
            s.items.append(parse_raw(p, il))
        else:
            k, vt = kv(il)
            if k in flags:
                setattr(s, flags[k], v_bool(il, vt))
            elif k == "Comment":
                s.comment = v_str(il, vt)
            elif k == "ConditionComment":
                s.ccomment = v_str(il, vt)
            elif k == "ActionComment":
                s.acomment = v_str(il, vt)
            elif k == "EvaluateEvery":
                s.delay = v_int(il, vt)
            elif k == "Version":
                s.version = v_int(il, vt)
            else:
                raise il.err("unknown Script property '%s'" % k)
    return s


def parse_group(p, l):
    g = Group()
    g.name = v_str(l, l.toks[1:])
    for il in p.block_lines():
        w = head_word(il)
        if w == "Script":
            g.items.append(parse_script(p, il))
        elif w == "RawChunk":
            g.items.append(parse_raw(p, il))
        else:
            k, vt = kv(il)
            if k == "Active":
                g.active = v_bool(il, vt)
            elif k == "Subroutine":
                g.subroutine = v_bool(il, vt)
            elif k == "Version":
                g.version = v_int(il, vt)
            else:
                raise il.err("unknown Group property '%s'" % k)
    return g


def parse_player(p, il):
    pl = {"name": v_str(il, il.toks[1:]), "hasName": 1, "hasScripts": 1,
          "dict": None, "list": ScriptList()}
    for jl in p.block_lines():
        jw = head_word(jl)
        if jw == "SideProperties":
            pl["dict"] = parse_dict(p)
        elif jw == "Script":
            pl["list"].items.append(parse_script(p, jl))
        elif jw == "Group":
            pl["list"].items.append(parse_group(p, jl))
        elif jw == "RawChunk":
            r = parse_raw(p, jl)
            if r.name == "ScriptList":
                pl["list"] = r
            else:
                pl["list"].items.append(r)
        else:
            k, vt = kv(jl)
            if k == "HasName":
                pl["hasName"] = v_bool(jl, vt)
            elif k == "HasScripts":
                pl["hasScripts"] = v_bool(jl, vt)
            elif k == "Version":
                pl["list"].version = v_int(jl, vt)
            else:
                raise jl.err("unknown Player property '%s'" % k)
    return pl


class TextBuild:
    """Collects what the parsed text file(s) describe and turns it into a ScbFile."""

    def __init__(self, folder=None):
        self.folder = folder
        self.f = ScbFile()
        self.players = []
        self.ps = None
        self.sp = None
        self.tm = None
        self.pool = []          # (name, dict) in the order they were read
        self.order = None       # team order from the index (folder mode)

    def read_file(self, fn):
        if not self.folder:
            raise ScbError("PlayerFile/TeamFile can only be used when encoding a folder")
        path = os.path.join(self.folder, fn)
        if not os.path.exists(path):
            raise ScbError("%s: file listed in %s does not exist" % (fn, INDEX_NAME))
        with open(path, "r", encoding="utf-8-sig") as fh:
            return Parser(fh.read(), fn)

    def team_block(self, p, il):
        """Body of a ScriptTeams block: Team blocks (+ index-only lines)."""
        for jl in p.block_lines():
            jw = head_word(jl)
            if jw == "Team":
                d = parse_dict(p)
                self.pool.append((team_name(d), d, "%s:%d" % (p.fname, jl.no)))
                continue
            k, vt = kv(jl)
            if k == "Version":
                self.teams_chunk().version = v_int(jl, vt)
            elif k == "Order":
                if self.order is None:
                    self.order = []
                self.order.append(v_str(jl, vt))
            elif k == "TeamFile":
                sub = self.read_file(v_str(jl, vt))
                self.include(sub, players_ok=False)
            else:
                raise jl.err("expected Team, got '%s'" % k)

    def teams_chunk(self):
        if self.tm is None:
            self.tm = Teams(DEFAULT_VERSION["ScriptTeams"])
            self.f.chunks.append(self.tm)
        return self.tm

    def include(self, p, players_ok=True):
        """A player file (or extra team file): Player block(s) and ScriptTeams block(s)."""
        while p.peek():
            l = p.next()
            w = head_word(l)
            if w == "Player" and players_ok:
                pl = parse_player(p, l)
                self.players.append(pl)
                if pl["hasScripts"]:
                    self.ps.lists.append(pl["list"])
            elif w == "ScriptTeams":
                self.teams_chunk()
                self.team_block(p, l)
            else:
                raise l.err("only %sScriptTeams blocks belong in this file, got '%s'"
                            % ("Player and " if players_ok else "", w))

    def top(self, p):
        while p.peek():
            l = p.next()
            w = head_word(l)
            if w == "SCBFile":
                for il in p.block_lines():
                    pass
            elif w == "PlayerScriptsList":
                self.ps = PlayerScripts(DEFAULT_VERSION["PlayerScriptsList"])
                self.f.chunks.append(self.ps)
                for il in p.block_lines():
                    iw = head_word(il)
                    if iw == "Player":
                        pl = parse_player(p, il)
                        self.players.append(pl)
                        if pl["hasScripts"]:
                            self.ps.lists.append(pl["list"])
                        continue
                    k, vt = kv(il)
                    if k == "Version":
                        self.ps.version = v_int(il, vt)
                    elif k == "PlayerFile":
                        self.include(self.read_file(v_str(il, vt)))
                    else:
                        raise il.err("unknown property '%s'" % k)
            elif w == "ScriptsPlayers":
                sp = self.sp = ScriptsPlayers(DEFAULT_VERSION["ScriptsPlayers"])
                sp._explicit = []
                for il in p.block_lines():
                    k, vt = kv(il)
                    if k == "Version":
                        sp.version = v_int(il, vt)
                    elif k == "ExportSideProperties":
                        sp.read_dicts = v_bool(il, vt)
                    elif k == "Name":
                        sp._explicit.append(v_str(il, vt))
                    else:
                        raise il.err("unknown ScriptsPlayers property '%s'" % k)
                self.f.chunks.append(sp)
            elif w == "ObjectsList":
                ol = Objects(DEFAULT_VERSION["ObjectsList"])
                for il in p.block_lines():
                    iw = head_word(il)
                    if iw == "Object":
                        ob = {"version": 3, "name": v_str(il, il.toks[1:]), "x": 0.0, "y": 0.0,
                              "z": 0.0, "angle": 0.0, "flags": 0, "props": []}
                        for jl in p.block_lines():
                            if head_word(jl) == "Properties":
                                ob["props"] = parse_dict(p)
                                continue
                            k, vt = kv(jl)
                            if k == "Position":
                                ob["x"], ob["y"], ob["z"] = v_coord(jl, vt)
                            elif k == "Angle":
                                ob["angle"] = v_real(jl, vt)
                            elif k == "Flags":
                                ob["flags"] = v_int(jl, vt)
                            else:
                                raise jl.err("unknown Object property '%s'" % k)
                        ol.items.append(ob)
                    elif iw == "RawChunk":
                        ol.items.append(parse_raw(p, il))
                    else:
                        k, vt = kv(il)
                        if k == "Version":
                            ol.version = v_int(il, vt)
                        else:
                            raise il.err("unknown property '%s'" % k)
                self.f.chunks.append(ol)
            elif w == "PolygonTriggers":
                tl = Triggers(3)
                for il in p.block_lines():
                    if head_word(il) != "Trigger":
                        raise il.err("expected Trigger")
                    t = {"name": v_str(il, il.toks[1:]), "id": 0, "water": 0, "river": 0,
                         "riverStart": 0, "points": []}
                    for jl in p.block_lines():
                        k, vt = kv(jl)
                        if k == "ID":
                            t["id"] = v_int(jl, vt)
                        elif k == "IsWater":
                            t["water"] = v_bool(jl, vt)
                        elif k == "IsRiver":
                            t["river"] = v_bool(jl, vt)
                        elif k == "RiverStart":
                            t["riverStart"] = v_int(jl, vt)
                        elif k == "Point":
                            t["points"].append(v_coord(jl, vt, int))
                        else:
                            raise jl.err("unknown Trigger property '%s'" % k)
                    tl.items.append(t)
                self.f.chunks.append(tl)
            elif w == "ScriptTeams":
                if self.tm is None:
                    self.tm = Teams(DEFAULT_VERSION["ScriptTeams"])
                    self.f.chunks.append(self.tm)
                elif self.tm not in self.f.chunks:
                    self.f.chunks.append(self.tm)
                else:
                    # teams already met in a player file: move the chunk here
                    self.f.chunks.remove(self.tm)
                    self.f.chunks.append(self.tm)
                self.team_block(p, l)
            elif w == "WaypointsList":
                wl = Waypoints(1)
                for il in p.block_lines():
                    k, vt = kv(il)
                    if k != "Link" or len(vt) != 2:
                        raise il.err("expected 'Link = id1 id2'")
                    wl.links.append((int(vt[0][1]), int(vt[1][1])))
                self.f.chunks.append(wl)
            elif w == "RawChunk":
                self.f.chunks.append(parse_raw(p, l))
            else:
                raise l.err("unknown top-level block '%s'" % w)

    def finish(self):
        sp = self.sp
        if sp is not None:
            if self.players:
                named = [pl for pl in self.players if pl["hasName"]]
                sp.names = [pl["name"] for pl in named]
                sp.dicts = [pl["dict"] for pl in named]
            else:
                sp.names = sp._explicit
                sp.dicts = [None] * len(sp.names)
            if sp.read_dicts:
                sp.dicts = [d if d is not None else [] for d in sp.dicts]
        if self.tm is not None:
            pool = list(self.pool)
            teams = []
            if self.order:
                used = [False] * len(pool)
                for n in self.order:
                    for j, (tn, d, where) in enumerate(pool):
                        if not used[j] and tn == n:
                            used[j] = True
                            teams.append(d)
                            break
                teams += [d for j, (tn, d, where) in enumerate(pool) if not used[j]]
            else:
                teams = [d for tn, d, where in pool]
            self.tm.teams = teams
            seen = {}
            for tn, d, where in pool:
                if tn in seen:
                    sys.stderr.write("warning: team '%s' is defined twice (%s and %s)\n"
                                     % (tn, seen[tn], where))
                seen[tn] = where
        return self.f


def from_text(text, fname="text"):
    global_db_check()
    b = TextBuild()
    b.top(Parser(text, fname))
    return b.finish()


def from_folder(folder):
    global_db_check()
    idx = os.path.join(folder, INDEX_NAME)
    if not os.path.exists(idx):
        raise ScbError("%s not found in %s - is this a folder made by 'decode'?" % (INDEX_NAME, folder))
    b = TextBuild(folder)
    with open(idx, "r", encoding="utf-8-sig") as fh:
        b.top(Parser(fh.read(), INDEX_NAME))
    return b.finish()


def global_db_check():
    if not DB.ok:
        sys.stderr.write("warning: scb_templates.json not found next to scb_tool.py - "
                         "run 'python scb_tool.py gendb' for names/sentences/validation\n")


# ============================================================================
# Validation
# ============================================================================
def check_model(f):
    warns = []
    players, scripts, subs, teams = set(), set(), set(), set()
    all_scripts = []

    def walk(items):
        for it in items:
            if isinstance(it, Group):
                walk(it.items)
            elif isinstance(it, Script):
                all_scripts.append(it)
                scripts.add(it.name)
                if it.subroutine:
                    subs.add(it.name)

    for c in f.chunks:
        if isinstance(c, ScriptsPlayers):
            players.update(c.names)
        elif isinstance(c, PlayerScripts):
            for sl in c.lists:
                if isinstance(sl, ScriptList):
                    walk(sl.items)
        elif isinstance(c, Teams):
            for d in c.teams:
                for k, t, v in d:
                    if k == "teamName":
                        teams.add(v)

    seen = {}
    for s in all_scripts:
        if s.name in seen:
            warns.append("script name '%s' is used more than once" % s.name)
        seen[s.name] = 1

    def loc(x):
        n = getattr(x, "_line", None)
        return (" (%s)" % n) if n else ""

    special_team = lambda n: n.startswith("<") or (n.startswith("team") and n[4:] in players)
    for s in all_scripts:
        if not any(isinstance(x, OrCond) for x in s.items) and not s.subroutine:
            pass
        for it in s.items:
            conds = it.conds if isinstance(it, OrCond) else [it]
            for c in conds:
                if not isinstance(c, Cond):
                    continue
                t = DB.table(c.is_action).get(c.name) if c.name else None
                where = "script '%s' %s %s%s" % (s.name, "action" if c.is_action else "condition",
                                                 c.name, loc(c))
                if DB.ok and not t:
                    warns.append("%s: not a known template" % where)
                if t:
                    want = t.get("params", [])
                    have = [DB.ptype_name(p.ptype) for p in c.params]
                    if have != want:
                        warns.append("%s: parameters are [%s], template expects [%s]"
                                     % (where, ", ".join(have), ", ".join(want)))
                for p in c.params:
                    tn = DB.ptype_name(p.ptype)
                    if tn == "SCRIPT" and p.s and p.s not in scripts:
                        warns.append("%s: script '%s' does not exist" % (where, p.s))
                    if tn == "SCRIPT_SUBROUTINE" and p.s and p.s not in subs:
                        warns.append("%s: subroutine '%s' does not exist (or isn't marked Subroutine)"
                                     % (where, p.s))
                    if tn == "TEAM" and p.s and p.s not in teams and not special_team(p.s):
                        warns.append("%s: team '%s' is not defined in ScriptTeams" % (where, p.s))

    script_keys = ("teamProductionCondition", "teamOnCreateScript", "teamOnIdleScript",
                   "teamOnUnitDestroyedScript", "teamOnDestroyedScript", "teamEnemySightedScript",
                   "teamAllClearScript")
    for c in f.chunks:
        if not isinstance(c, Teams):
            continue
        for d in c.teams:
            dd = {k: v for k, t, v in d}
            name = dd.get("teamName", "?")
            if "teamName" not in dd:
                warns.append("a team has no teamName")
            own = dd.get("teamOwner")
            if players and own not in players:
                warns.append("team '%s': owner '%s' is not one of the players (%s) - the game will skip it"
                             % (name, own, ", ".join(sorted(players))))
            for k in script_keys:
                v = dd.get(k)
                if v and v not in scripts:
                    warns.append("team '%s': %s '%s' does not exist" % (name, k, v))
            for i in range(1, 8):
                ut = dd.get("teamUnitType%d" % i)
                mn = dd.get("teamUnitMinCount%d" % i, 0)
                mx = dd.get("teamUnitMaxCount%d" % i, 0)
                if ut and isinstance(mn, int) and isinstance(mx, int) and mn > mx:
                    warns.append("team '%s': unit %d (%s) min %d > max %d" % (name, i, ut, mn, mx))
    return warns


# ============================================================================
# gendb / reference
# ============================================================================
def c_string_concat(s):
    parts = re.findall(r'"((?:[^"\\]|\\.)*)"', s)
    out = "".join(parts)
    return bytes(out, "latin-1").decode("unicode_escape")


def strip_c_comments(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    return re.sub(r"//[^\n]*", "", t)


def parse_enum(text, enum_name):
    m = re.search(r"enum\s+%s\s*\{(.*?)NUM_ITEMS" % enum_name, text, re.S)
    if not m:
        raise ScbError("enum %s not found" % enum_name)
    body = strip_c_comments(m.group(1))
    names = []
    for part in body.split(","):
        part = part.strip()
        if not part:
            continue
        if not re.match(r"^\w+$", part):
            raise ScbError("unexpected enum entry %r in %s" % (part, enum_name))
        names.append(part)
    return names


def find_src_root(given):
    cands = [given] if given else [os.path.join(HERE, "..", ".."), os.path.join(HERE, ".."), os.getcwd()]
    for c in cands:
        if c and os.path.exists(os.path.join(c, "GeneralsMD", "Code", "GameEngine", "Include",
                                             "GameLogic", "Scripts.h")):
            return os.path.abspath(c)
    raise ScbError("can't find the GeneralsGameCode source - pass --src <repo root>")


def gendb(src):
    root = find_src_root(src)
    ge = os.path.join(root, "GeneralsMD", "Code", "GameEngine")
    rd = lambda *p: open(os.path.join(ge, *p), "r", encoding="latin-1").read()
    hdr = rd("Include", "GameLogic", "Scripts.h")
    eng = rd("Source", "GameLogic", "ScriptEngine", "ScriptEngine.cpp")
    keys_h = rd("Include", "Common", "WellKnownKeys.h")

    action_ids = {n: i for i, n in enumerate(parse_enum(hdr, "ScriptActionType"))}
    cond_ids = {n: i for i, n in enumerate(parse_enum(hdr, "ConditionType"))}
    m = re.search(r"enum\s+ParameterType\s*\{(.*?)NUM_ITEMS", hdr, re.S)
    ptypes = [x.strip().split("=")[0].strip() for x in strip_c_comments(m.group(1)).split(",")
              if x.strip()]

    heads = list(re.finditer(
        r"curTemplate\s*=\s*&m_(action|condition)Templates\[\s*(?:ScriptAction|Condition)::(\w+)\s*\]\s*;",
        eng))
    db = {"actions": {}, "conditions": {}, "paramTypes": ptypes, "keys": {}}
    for i, h in enumerate(heads):
        kind, enum_name = h.group(1), h.group(2)
        body = eng[h.end(): heads[i + 1].start() if i + 1 < len(heads) else len(eng)]
        nm = re.search(r'm_internalName\s*=\s*"([^"]*)"', body)
        ui = re.search(r'm_uiName\s*=\s*((?:"(?:[^"\\]|\\.)*"\s*)+);', body)
        params = {int(a): b for a, b in re.findall(r"m_parameters\[(\d+)\]\s*=\s*Parameter::(\w+)", body)}
        strs = {int(a): c_string_concat(b) for a, b in
                re.findall(r'm_uiStrings\[(\d+)\]\s*=\s*((?:"(?:[^"\\]|\\.)*"\s*)+);', body)}
        npar = re.search(r"m_numParameters\s*=\s*(\d+)", body)
        n = int(npar.group(1)) if npar else len(params)
        ids = action_ids if kind == "action" else cond_ids
        if enum_name not in ids:
            continue
        internal = nm.group(1) if nm else enum_name
        db["actions" if kind == "action" else "conditions"][internal] = {
            "id": ids[enum_name],
            "enum": enum_name,
            "ui": c_string_concat(ui.group(1)) if ui else "",
            "params": [params.get(j, "INT") for j in range(n)],
            "strings": [strs[j] for j in sorted(strs)],
        }

    for m in re.finditer(r"/\*\*(.*?)\*/\s*DEFINE_KEY\((\w+)\)", keys_h, re.S):
        info = {}
        for line in m.group(1).splitlines():
            mm = re.match(r"\s*(Which|Type|Usage)\s*:\s*(.*)", line)
            if mm:
                info[mm.group(1).lower()] = mm.group(2).strip()
        db["keys"][m.group(2)] = info

    with open(DB_PATH, "w", encoding="utf-8") as f:
        json.dump(db, f, indent=1, sort_keys=True)
    print("wrote %s: %d actions (of %d in enum), %d conditions (of %d), %d dict keys"
          % (DB_PATH, len(db["actions"]), len(action_ids), len(db["conditions"]),
             len(cond_ids), len(db["keys"])))


def reference(out_path):
    if not DB.ok:
        raise ScbError("run 'gendb' first")
    L = ["; scb_tool reference - generated from the engine source (scb_templates.json)",
         "; Use the NAME after Condition / Action; list the parameters in this order.", ""]

    def section(title, table, kw):
        L.append("; " + "=" * 76)
        L.append("; %s" % title)
        L.append("; " + "=" * 76)
        by_cat = sorted(table.items(), key=lambda kv: (kv[1]["ui"].lower(), kv[0]))
        for name, t in by_cat:
            ui = t["ui"].replace("_/", " / ").replace("/", " / ")
            ui = re.sub(r"\s+/\s+", " / ", ui).strip()
            L.append("")
            L.append("%s %s   ; [%s]" % (kw, name, ui))
            sent = []
            strs = t.get("strings", [])
            for i, s in enumerate(strs):
                sent.append(s)
                if i < len(t["params"]):
                    sent.append("<%s>" % t["params"][i])
            if sent:
                L.append("  ; " + re.sub(r"\s+", " ", "".join(sent)).strip())
            for p in t["params"]:
                L.append("  %s = ..." % p)
            L.append("End")
    section("CONDITIONS", DB.conditions, "Condition")
    L.append("")
    section("ACTIONS", DB.actions, "Action")
    L.append("")
    L.append("; " + "=" * 76)
    L.append("; TEAM / PLAYER KEYS (WellKnownKeys.h)")
    L.append("; " + "=" * 76)
    for k in sorted(DB.keys):
        info = DB.keys[k]
        if info.get("which", "").lower().startswith("team"):
            L.append("%-40s ; %-12s %s" % (k, info.get("type", ""), info.get("usage", "")))
    L.append("")
    L.append("; Parameter value notes")
    L.append(";   COMPARISON = LESS_THAN | LESS_EQUAL | EQUAL | GREATER_EQUAL | GREATER | NOT_EQUAL")
    L.append(";   BOOLEAN = Yes | No")
    L.append(";   COORD3D = (x, y, z)")
    L.append(";   Number types: " + ", ".join(sorted(INT_PARAMS | REAL_PARAMS)))
    L.append(";   Everything else is a \"quoted string\" (team, script, object type, ...)")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(L) + "\n")
    print("wrote %s" % out_path)


# ============================================================================
# CLI
# ============================================================================
def is_folder_target(path):
    return not path.lower().endswith(".txt")


def cmd_decode(a):
    data = open(a.input, "rb").read()
    f = read_scb(data)
    global_db_check()
    out = a.output or os.path.splitext(a.input)[0]
    src = os.path.basename(a.input)
    if is_folder_target(out):
        files = to_folder(f, src, out)
        print("wrote %d files to %s\\" % (len(files), out))
        for fn in files:
            print("  " + fn)
    else:
        with open(out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(to_text(f, src))
        print("wrote %s" % out)


def load_text_or_folder(path):
    if os.path.isdir(path):
        return from_folder(path)
    if path.lower().endswith(".scb"):
        return read_scb(open(path, "rb").read())
    with open(path, "r", encoding="utf-8-sig") as fh:
        return from_text(fh.read(), os.path.basename(path))


def cmd_encode(a):
    src = a.input.rstrip("\\/")
    if src.lower().endswith(".scb"):
        raise ScbError("encode takes a decoded folder or .txt file, not an .scb")
    f = load_text_or_folder(src)
    warns = check_model(f)
    for w in warns:
        sys.stderr.write("warning: %s\n" % w)
    out = a.output or (src + ".scb" if os.path.isdir(src) else os.path.splitext(src)[0] + ".scb")
    data = write_scb(f)
    if os.path.exists(out):
        bak = out + ".bak"
        if not os.path.exists(bak):
            with open(out, "rb") as fi, open(bak, "wb") as fo:
                fo.write(fi.read())
            print("backed up the existing %s to %s" % (out, bak))
    with open(out, "wb") as fh:
        fh.write(data)
    print("wrote %s (%d bytes, %d warning%s)" % (out, len(data), len(warns), "" if len(warns) == 1 else "s"))


def cmd_check(a):
    f = load_text_or_folder(a.input.rstrip("\\/"))
    warns = check_model(f)
    for w in warns:
        print("warning: %s" % w)
    print("%d warning(s)" % len(warns))


def compare(name, plain, rebuilt, text_of_orig):
    if rebuilt == plain:
        print("OK   %s: reproduces the original byte for byte" % name)
        return True
    text2 = to_text(read_scb(rebuilt), "?")
    if text2 == text_of_orig:
        print("OK   %s: identical content (bytes differ only in layout, %d vs %d bytes)"
              % (name, len(rebuilt), len(plain)))
        return True
    print("FAIL %s - please report this. First differences:" % name)
    for line in list(difflib.unified_diff(text_of_orig.splitlines(), text2.splitlines(), lineterm=""))[:40]:
        print(line)
    return False


def cmd_verify(a):
    import tempfile
    orig = open(a.input, "rb").read()
    plain, comp = maybe_decompress(orig)
    f = read_scb(orig)
    text = to_text(f, "?")
    ok = compare("single .txt", plain, write_scb(from_text(text)), text)
    with tempfile.TemporaryDirectory() as tmp:
        folder = os.path.join(tmp, "decoded")
        to_folder(f, "?", folder)
        ok = compare("folder", plain, write_scb(from_folder(folder)), text) and ok
    if comp:
        print("(the original was %s-compressed; compared after decompression)" % comp)
    if not ok:
        sys.exit(1)


def main():
    global DB
    ap = argparse.ArgumentParser(description="SkirmishScripts.scb <-> text converter")
    sp = ap.add_subparsers(dest="cmd", required=True)
    p = sp.add_parser("decode", help=".scb -> folder of per-player .txt files (or one .txt if the output ends in .txt)")
    p.add_argument("input"); p.add_argument("output", nargs="?")
    p = sp.add_parser("encode", help="folder (or .txt) -> .scb")
    p.add_argument("input"); p.add_argument("output", nargs="?")
    p = sp.add_parser("verify", help="round-trip test on an .scb"); p.add_argument("input")
    p = sp.add_parser("check", help="look for broken references (folder, .txt or .scb)"); p.add_argument("input")
    p = sp.add_parser("gendb", help="build scb_templates.json from the engine source")
    p.add_argument("--src", help="GeneralsGameCode root (default: auto)")
    p = sp.add_parser("reference", help="write a list of all conditions/actions/team keys")
    p.add_argument("output", nargs="?", default=os.path.join(HERE, "scb_reference.txt"))
    a = ap.parse_args()
    try:
        if a.cmd == "gendb":
            gendb(a.src)
            return
        DB = TemplateDB.load()
        {"decode": cmd_decode, "encode": cmd_encode, "verify": cmd_verify, "check": cmd_check,
         "reference": lambda a: reference(a.output)}[a.cmd](a)
    except ScbError as e:
        sys.stderr.write("error: %s\n" % e)
        sys.exit(1)
    except (IOError, OSError) as e:
        sys.stderr.write("error: %s\n" % e)
        sys.exit(1)


if __name__ == "__main__":
    main()
