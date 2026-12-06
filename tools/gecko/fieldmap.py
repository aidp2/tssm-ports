
"""Generate Gecko field registrations from a local, configured GGVE78 build.

Example: python tools/gecko/fieldmap.py --gc E:/tssm-rel/v099/ghost-dol
    --work D:/TSSM/work/gecko-engine/probe

MWCC compiles the actual translation units with one extra array of field
addresses. ELF relocations give the root-relative retail offsets, including for
file statics and anonymous structures. The PC compiler binds each named member
in the emitted registration to its actual native type and address.
"""
import argparse
from collections import defaultdict
import re
import subprocess
import struct
from pathlib import Path

from roots import ROOT, demangle, roots, symbols, unit_path

DEST = ROOT / "src/SB/Core/pc/gecko"
ANCHORS = {
    "globals.player.g.PowerUp[0]": 0xAD9,
    "globals.player.sb.Health": 0xF60,
    "globals.player.patrick.Health": 0x13D0,
    "globals.player.ControlOffTimer": 0x18C4,
    "globals.player.carry.fruitLifetime": 0x1A2C,
    "globals.player.CurrentUnusedSkillPoints": 0x1EC8,
    "mPad[0].on": 0x2C,
}

def unpack(fmt, data, offset):
    return struct.unpack_from(">" + fmt, data, offset)

def read_probe(path):
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x01\x02":
        raise ValueError("expected a 32-bit big-endian ELF object")
    start, = unpack("I", data, 32)
    size, count = unpack("HH", data, 46)
    sections = [unpack("IIIIIIIIII", data, start + i * size) for i in range(count)]
    for sec in sections:
        if sec[1] != 2:
            continue
        strings = sections[sec[6]]
        names = data[strings[4]:strings[4] + strings[5]]
        found = {}
        for p in range(sec[4], sec[4] + sec[5], sec[9]):
            name, value, nbytes, _, _, index = unpack("IIIBBH", data, p)
            name = names[name:names.index(0, name)]
            if b"geckoProbe" in name:
                found[name] = (value, nbytes, index)
        if len(found) == 2:
            break
    else:
        raise ValueError("probe symbols not found")

    def probe(suffix):
        options = [entry for name, entry in found.items() if suffix in name]
        if len(options) != 1:
            raise ValueError(f"missing or ambiguous probe {suffix}")
        return options[0]

    value, nbytes, index = probe(b"Sizes")
    widths = unpack(f"{nbytes // 4}I", data, sections[index][4] + value)
    value, nbytes, index = probe(b"Pointers")
    pointers = {}
    for sec in sections:
        if sec[1] not in (4, 9) or sec[7] != index:
            continue
        for p in range(sec[4], sec[4] + sec[5], sec[9]):
            offset, info = unpack("II", data, p)
            if value <= offset < value + nbytes:
                if info & 255 != 1:
                    raise ValueError("expected R_PPC_ADDR32")
                addend, = (unpack("i", data, p + 8) if sec[1] == 4
                           else unpack("i", data, sections[index][4] + offset))
                pointers[(offset - value) // 4] = (info >> 8, addend)
    if len(pointers) != len(widths) or nbytes != len(widths) * 4:
        raise ValueError(f"incomplete probe: {len(pointers)} pointers, {len(widths)} widths")
    return [pointers[i] for i in range(len(widths))], widths

def compile_probe(gc, work, unit, expressions):
    source = work / f"{unit}_gecko_probe.cpp"
    obj = source.with_suffix(".o")
    include = ["include", "src/PowerPC_EABI_Support/include", "src/dolphin/include",
               "src/dolphin/src", "src", "build/GGVE78/include", "include/bink", "include/inline",
               "include/rwsdk", "src/SB/Core/gc", "src/SB/Core/x", "src/SB/Game"]
    compiler = gc / "build/compilers/GC/2.6/mwcceppc.exe"
    flags = ["-nodefaults", "-proc", "gekko", "-align", "powerpc", "-enum", "int",
             "-fp", "hardware", "-Cpp_exceptions", "off", "-O4,p", "-pragma", "cats off",
             "-maxerrors", "5", "-nosyspath", "-RTTI", "off", "-fp_contract", "on",
             "-multibyte", "-DBUILD_VERSION=0", "-DVERSION_GGVE78", "-DNDEBUG=1", "-lang=C++",
             "-common", "on", "-char", "unsigned", "-str", "reuse,pool,readonly",
             "-use_lmw_stmw", "on", "-pragma", "cpp_extensions on", "-inline", "auto,deferred",
             "-gccinc", "-DGAMECUBE", "-prefix", "SBPrefix.mch"]
    source.write_text(
        f'#include "{(gc / unit_path(unit)).as_posix()}"\n'
        'extern "C" {\nconst void* geckoProbePointers[] = {\n'
        + "".join(f"    &({expr}),\n" for expr in expressions)
        + "};\nunsigned int geckoProbeSizes[] = {\n"
        + "".join(f"    sizeof({expr}),\n" for expr in expressions)
        + "};\n}\n", encoding="ascii"
    )
    command = [str(compiler), *flags, *[part for directory in include for part in ("-i", directory)],
               "-c", str(source), "-o", str(obj)]
    subprocess.run(command, cwd=gc, check=True)
    return read_probe(obj)

def build(gc, work):
    units = defaultdict(list)
    retail = symbols()
    for unit, symbol, fields in roots():
        section, address, kind, size = retail[symbol]
        if kind != "object":
            raise ValueError(f"{symbol} is not an object")
        units[unit].append((demangle(symbol), address, size, fields))

    output = {}
    for unit, entries in sorted(units.items()):
        print(f"Probing {unit}", flush=True)
        names = [name for root, _, _, fields in entries
                 for name in [root, *(root + member for member, _, _ in fields)]]
        pointers, widths = compile_probe(gc, work, unit, names)
        rows = ["// Generated by tools/gecko/fieldmap.py. Edit tools/gecko/roots.py.",
                '#include "iGeckoMemory.h"', "",
                f"void GeckoRegister_{unit}(Gecko::Memory& memory)", "{", "    using namespace Gecko;"]
        position = 0
        for root, addr, root_size, fields in entries:
            if root_size != widths[position]:
                raise ValueError(f"{root}: symbol size {root_size:#x}, MWCC size {widths[position]:#x}")
            sym, base = pointers[position]
            position += 1
            for member, flags, maximum in fields:
                expr = root + member
                field_sym, addend = pointers[position]
                width = widths[position]
                position += 1
                offset = addend - base
                if sym != field_sym or offset < 0 or offset + width > root_size:
                    raise ValueError(f"{expr}: invalid root-relative relocation")
                if expr in ANCHORS and ANCHORS[expr] != offset:
                    raise ValueError(f"{expr}: MWCC offset {offset:#x} disagrees with atlas")
                if width not in (1, 2, 4, 8):
                    raise ValueError(f"{expr}: unsupported width {width}")
                if "Ptr" in flags:
                    if width != 4:
                        raise ValueError(f"{expr}: expected a four-byte retail pointer")
                    writable = "false" if "ReadOnly" in flags else "true"
                    flags = flags.replace(" | Ptr", "").replace("Ptr | ", "")
                    call = f'pointer(0x{addr + offset:08X}, "{expr}", {expr}, {flags}, {writable})'
                else:
                    call = f'scalar(0x{addr + offset:08X}, {width}, "{expr}", {expr}, {flags}, {maximum})'
                rows.append(f"    memory.fields.push_back({call});")
        rows.append("}")
        output[DEST / f"roots_{unit}.inc"] = "\n".join(rows) + "\n"
    return output

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gc", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    args.work.mkdir(parents=True, exist_ok=True)
    output = build(args.gc.resolve(), args.work.resolve())
    for path, contents in output.items():
        if args.check:
            if path.read_text(encoding="utf-8") != contents:
                raise SystemExit(f"{path}: generated map is stale")
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents, encoding="utf-8", newline="\n")

if __name__ == "__main__":
    main()
