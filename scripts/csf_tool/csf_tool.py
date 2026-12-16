#!/usr/bin/env python3
"""
csf_tool.py - convert C&C Generals / Zero Hour string tables (.csf) to an
editable INI-style text file and back.

Usage
-----
    python csf_tool.py dump  generals.csf  generals.csf.ini
    python csf_tool.py build generals.csf.ini  generals.csf
    python csf_tool.py check generals.csf          (dump+build in memory, verify byte-identical)

If the output path is omitted, dump writes <input>.ini and build writes the
input name with .ini stripped (or .csf appended).

Text format (UTF-8)
-------------------
    ; comment lines start with ';' or '//'

    Header
      Version  = 3
      Language = 0        ; 0 = English
      Reserved = 0
    End

    GUI:BioNameEntry_Pos7
      Text = "General Alexander"
    End

    DIALOGEVENT:SomeLine
      Text = "Line one\\nLine two"
      Wave = some_audio_file   ; optional -> stored as a STRW (string + wave) entry
    End

* One block per label, in file order. The label name is the block header line.
* Each Text line is one string. A label may hold several (the game only uses
  the first). A Wave line attaches to the Text line before it.
* Escapes inside quotes: \\n newline, \\r CR, \\t tab, \\" quote, \\\\ backslash,
  \\uXXXX any UTF-16 code unit. Other characters (umlauts, Cyrillic, CJK ...)
  are written as plain UTF-8.
* Header counts (labels / strings) are recalculated on build, so you can add or
  remove blocks freely.
"""

import argparse
import struct
import sys

# FourCCs exactly as the engine defines them (GameText.cpp), stored little-endian.
CSF_ID = 0x43534620              # 'CSF '  -> bytes b' FSC'
CSF_LABEL = 0x4C424C20           # 'LBL '  -> bytes b' LBL'
CSF_STRING = 0x53545220          # 'STR '  -> bytes b' RTS'
CSF_STRINGWITHWAVE = 0x53545257  # 'STRW'  -> bytes b'WRTS'


class CsfError(Exception):
    pass


# --------------------------------------------------------------------------
# Binary .csf
# --------------------------------------------------------------------------

def read_csf(data):
    """Return (header dict, list of (label, [(text, wave_or_None), ...]))."""
    if len(data) < 24:
        raise CsfError("file too small to be a CSF")
    ident, version, num_labels, num_strings, reserved, lang = struct.unpack_from("<6i", data, 0)
    if ident != CSF_ID:
        raise CsfError("not a CSF file (bad header id)")
    pos = 24
    labels = []

    def take(n):
        nonlocal pos
        if pos + n > len(data):
            raise CsfError("unexpected end of file at offset %d" % pos)
        chunk = data[pos:pos + n]
        pos += n
        return chunk

    def take_int():
        return struct.unpack("<i", take(4))[0]

    while pos < len(data):
        if len(data) - pos < 4:
            raise CsfError("trailing garbage at offset %d" % pos)
        if take_int() != CSF_LABEL:
            raise CsfError("expected label id at offset %d" % (pos - 4))
        count = take_int()
        name = take(take_int()).decode("latin-1")
        strings = []
        for _ in range(count):
            sid = take_int()
            if sid not in (CSF_STRING, CSF_STRINGWITHWAVE):
                raise CsfError("bad string id in label %r" % name)
            raw = bytes(b ^ 0xFF for b in take(take_int() * 2))  # ~ on each UTF-16 unit
            text = raw.decode("utf-16-le", errors="surrogatepass")
            wave = None
            if sid == CSF_STRINGWITHWAVE:
                wave = take(take_int()).decode("latin-1")
            strings.append((text, wave))
        labels.append((name, strings))

    if len(labels) != num_labels:
        print("note: header says %d labels, found %d" % (num_labels, len(labels)), file=sys.stderr)
    header = {"Version": version, "Language": lang, "Reserved": reserved}
    return header, labels


def write_csf(header, labels):
    out = bytearray()
    total_strings = sum(len(s) for _, s in labels)
    out += struct.pack("<6i", CSF_ID, header.get("Version", 3), len(labels), total_strings,
                       header.get("Reserved", 0), header.get("Language", 0))
    for name, strings in labels:
        lname = name.encode("latin-1")
        out += struct.pack("<iii", CSF_LABEL, len(strings), len(lname)) + lname
        for text, wave in strings:
            raw = text.encode("utf-16-le", errors="surrogatepass")
            out += struct.pack("<ii", CSF_STRINGWITHWAVE if wave is not None else CSF_STRING, len(raw) // 2)
            out += bytes(b ^ 0xFF for b in raw)
            if wave is not None:
                w = wave.encode("latin-1")
                out += struct.pack("<i", len(w)) + w
    return bytes(out)


# --------------------------------------------------------------------------
# Text format
# --------------------------------------------------------------------------

_ESC_OUT = {"\\": "\\\\", '"': '\\"', "\n": "\\n", "\r": "\\r", "\t": "\\t"}
_ESC_IN = {"\\": "\\", '"': '"', "n": "\n", "r": "\r", "t": "\t"}


def escape(s):
    parts = []
    for ch in s:
        if ch in _ESC_OUT:
            parts.append(_ESC_OUT[ch])
        elif (ord(ch) < 0x20 or 0x7F <= ord(ch) <= 0x9F or 0xD800 <= ord(ch) <= 0xDFFF
              or ch in "\u2028\u2029"):
            # C0/C1 controls and Unicode line separators are escaped so that
            # they can never break the one-label-per-line text format.
            parts.append("\\u%04X" % ord(ch))
        else:
            parts.append(ch)
    return "".join(parts)


def parse_quoted(line, start, where):
    """line[start] must be '"'. Returns (string, index after closing quote)."""
    i = start + 1
    out = []
    while i < len(line):
        ch = line[i]
        if ch == '"':
            return "".join(out), i + 1
        if ch == "\\":
            if i + 1 >= len(line):
                break
            nxt = line[i + 1]
            if nxt in _ESC_IN:
                out.append(_ESC_IN[nxt])
                i += 2
                continue
            if nxt == "u" and i + 6 <= len(line):
                try:
                    out.append(chr(int(line[i + 2:i + 6], 16)))
                    i += 6
                    continue
                except ValueError:
                    pass
            raise CsfError("%s: unknown escape '\\%s'" % (where, nxt))
        out.append(ch)
        i += 1
    raise CsfError("%s: missing closing quote" % where)


def strip_comment(s):
    for marker in (";", "//"):
        k = s.find(marker)
        if k >= 0:
            s = s[:k]
    return s.strip()


def dump_text(header, labels, source_name=""):
    lines = [
        "; CSF string table dump%s" % (" of " + source_name if source_name else ""),
        "; Edit freely, then rebuild with:  python csf_tool.py build <this file> <out.csf>",
        "; Escapes inside quotes: \\n \\r \\t \\\" \\\\ \\uXXXX",
        "",
        "Header",
        "  Version  = %d" % header["Version"],
        "  Language = %d" % header["Language"],
        "  Reserved = %d" % header["Reserved"],
        "End",
        "",
    ]
    for name, strings in labels:
        lines.append(name)
        for text, wave in strings:
            lines.append('  Text = "%s"' % escape(text))
            if wave is not None:
                lines.append("  Wave = %s" % wave)
        lines.append("End")
        lines.append("")
    return "\n".join(lines)


def parse_text(text):
    header = {"Version": 3, "Language": 0, "Reserved": 0}
    labels = []
    seen = {}
    current = None  # (name, strings list) or "HEADER"
    # Split on LF only: str.splitlines() also breaks on U+0085, U+2028 etc.,
    # which do occur inside some stock strings.
    for lineno, raw in enumerate(text.replace("\r\n", "\n").split("\n"), 1):
        where = "line %d" % lineno
        line = raw.strip()
        if not line or line.startswith(";") or line.startswith("//"):
            continue

        if current is None:
            name = strip_comment(line) if not line.startswith('"') else line
            if name.lower() == "end":
                raise CsfError("%s: 'End' without an open block" % where)
            if name.lower() == "header":
                current = "HEADER"
                continue
            if name in seen:
                print("warning: %s: duplicate label %r (first at line %d)" % (where, name, seen[name]),
                      file=sys.stderr)
            seen[name] = lineno
            current = (name, [])
            labels.append(current)
            continue

        if strip_comment(line).lower() == "end":
            current = None
            continue

        if "=" not in line:
            raise CsfError("%s: expected 'Key = value' or 'End', got: %s" % (where, line))
        key, _, value = line.partition("=")
        key = key.strip().lower()
        value = value.strip()

        if current == "HEADER":
            v = strip_comment(value)
            if key in ("version", "language", "reserved"):
                header[key.capitalize()] = int(v)
                continue
            raise CsfError("%s: unknown header key %r" % (where, key))

        name, strings = current
        if key == "text":
            if not value.startswith('"'):
                raise CsfError("%s: Text value must be in double quotes" % where)
            s, end = parse_quoted(value, 0, where)
            rest = value[end:].strip()
            if rest and not (rest.startswith(";") or rest.startswith("//")):
                raise CsfError("%s: unexpected text after closing quote: %s" % (where, rest))
            strings.append((s, None))
        elif key == "wave":
            if not strings:
                raise CsfError("%s: Wave must follow a Text line" % where)
            if strings[-1][1] is not None:
                raise CsfError("%s: this Text already has a Wave" % where)
            strings[-1] = (strings[-1][0], strip_comment(value))
        else:
            raise CsfError("%s: unknown key %r in label %r" % (where, key, name))

    if current is not None:
        raise CsfError("end of file: block %r is missing its 'End'" %
                       ("Header" if current == "HEADER" else current[0]))
    return header, labels


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------

def main(argv=None):
    ap = argparse.ArgumentParser(description="Convert Generals .csf string tables to/from INI-style text.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    d = sub.add_parser("dump", help=".csf -> text")
    d.add_argument("csf")
    d.add_argument("out", nargs="?")
    b = sub.add_parser("build", help="text -> .csf")
    b.add_argument("txt")
    b.add_argument("out", nargs="?")
    c = sub.add_parser("check", help="verify a .csf survives dump+build byte-for-byte")
    c.add_argument("csf")
    args = ap.parse_args(argv)

    try:
        if args.cmd == "dump":
            with open(args.csf, "rb") as f:
                header, labels = read_csf(f.read())
            out = args.out or args.csf + ".ini"
            with open(out, "w", encoding="utf-8", newline="\n") as f:
                f.write(dump_text(header, labels, args.csf.replace("\\", "/").split("/")[-1]))
            print("dumped %d labels -> %s" % (len(labels), out))

        elif args.cmd == "build":
            with open(args.txt, "r", encoding="utf-8-sig") as f:
                header, labels = parse_text(f.read())
            out = args.out or (args.txt[:-4] if args.txt.lower().endswith(".ini") else args.txt + ".csf")
            with open(out, "wb") as f:
                f.write(write_csf(header, labels))
            print("built %d labels / %d strings -> %s" % (len(labels), sum(len(s) for _, s in labels), out))

        elif args.cmd == "check":
            with open(args.csf, "rb") as f:
                original = f.read()
            header, labels = read_csf(original)
            rebuilt = write_csf(*parse_text(dump_text(header, labels)))
            if rebuilt == original:
                print("OK: %d labels round-trip byte-identical" % len(labels))
            else:
                print("DIFFERENT: rebuilt %d bytes vs original %d bytes" % (len(rebuilt), len(original)))
                return 1
    except (CsfError, OSError, ValueError) as e:
        print("error: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
