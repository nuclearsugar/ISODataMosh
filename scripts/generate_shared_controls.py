#!/usr/bin/env python3
"""Generate the bounded shared FFGL control pool from the authoritative catalogs.

Each bay has the same fixed set of real ranges. Extra sliders preserve important
factory defaults. Option labels and units follow the selected Mod.
"""
from __future__ import annotations

import collections
import csv
import io
import json
import math
import pathlib
import re

from generate_native_scripts import read_menu

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA = ROOT / "src" / "scripts"
DOCS = ROOT / "docs"
HOST_PARAMETER_LIMIT = 512
NON_BAY_AND_LEGACY_PARAMETERS = 93  # Includes the three Help readouts.
COMMON_CONTROLS_PER_BAY = 6
BAY_COUNT = 3
LEGACY_POOL_SIZE = 104  # Three dedicated Bit Planes slots follow this pool.
BIT_PLANES = 174
EXPECTED_SCRIPT_COUNT = 143
EXPECTED_LEGACY_COUNT = 52
EXPECTED_NATIVE_COUNT = 91
FIELD_NAMES = {
    "ScriptLength": "Length",
    "ScriptAmount": "Amount",
    "ScriptThreshold": "Threshold",
    "ScriptPercent": "Percent",
    "ScriptFeedback": "Feedback",
    "ScriptDirection": "Direction",
}


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def host_layout(slots: int) -> tuple[list[int], int, dict[int, str]]:
    """Resolve the two jumps in the FFGL enum without evaluating arbitrary C++."""
    header = (ROOT / "src/ISODatamosh.hpp").read_text(encoding="utf-8")
    body = re.search(r"enum\s+Parameter\s*:\s*unsigned\s*\{([^}]+)\}", header)
    require(body is not None, "Missing host Parameter enum")
    entries = re.sub(r"//[^\n]*", "", body[1]).strip().rstrip(",").split(",")
    entries = [re.sub(r"\s+", "", item) for item in entries]
    first = entries.index("FirstSharedParameter")
    stride = slots + COMMON_CONTROLS_PER_BAY
    require(entries[first+1:first+4] == [
        "FirstExtraBay=FirstSharedParameter+ISO_SHARED_PARAMETER_COUNT",
        "FirstSignalFlow=FirstExtraBay+(iso::ModBayCount-1)*(6+ISO_SHARED_PARAMETER_COUNT)",
        "SignalFlowStage1=FirstSignalFlow"], "Review changed Bay addressing")
    types = (ROOT / "include/DatamoshTypes.hpp").read_text(encoding="utf-8")
    require(re.search(rf"\bModBayCount\s*=\s*{BAY_COUNT}\s*;", types), "Review Bay count")
    bases = [first + bay * stride for bay in range(BAY_COUNT)]
    require(bases == [58, 171, 284], f"Unexpected host Bay slot bases: {bases}")
    tail = ["SignalFlowStage1"] + entries[first+4:]
    require(tail[-4:] == ["HelpAttribute", "HelpDescription", "HelpVersion", "ParameterCount"],
            "Unexpected final FFGL controls")
    require(all(re.fullmatch(r"\w+", name) for name in entries[:first] + tail),
            "Unreviewed parameter enum assignment")
    names = dict(enumerate(entries[:first]))
    names.update(enumerate(tail, bases[-1]+slots))
    count = bases[-1] + slots + len(tail) - 1
    require(BAY_COUNT * stride + NON_BAY_AND_LEGACY_PARAMETERS == count == 432,
            f"Host budget disagrees with the Parameter enum ({count})")
    require(count <= HOST_PARAMETER_LIMIT, "Mod bay registration exceeds host limit")
    return bases, count, names


def c_string(value: str) -> str:
    return json.dumps(value, ensure_ascii=False)


def number(value: float) -> str:
    # The SDK stores range/default values as floats, as did the original banks.
    text = format(float(value), ".9g")
    if "." not in text and "e" not in text.lower():
        text += ".0"
    return text + "f"


def write_if_changed(path: pathlib.Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        path.write_text(text, encoding="utf-8")


def control(raw: dict, *, field: str, native_index: int) -> dict:
    options = list(raw.get("options", []))
    result = {
        "name": str(raw["name"]),
        "minimum": float(raw["min"]),
        "maximum": float(raw["max"]),
        "initial": float(raw["default"]),
        "integer": bool(raw.get("integer", False)),
        "options": options,
        "option_values": list(range(len(options))),
        "unit": str(raw.get("unit", "")),
        "field": field,
        "native_index": native_index,
    }
    lo, hi, initial = (result[k] for k in ("minimum", "maximum", "initial"))
    require(all(math.isfinite(v) for v in (lo, hi, initial)), "Nonfinite control contract")
    require(lo <= initial <= hi and lo < hi, f"Invalid range/default for {result['name']}")
    if result["integer"]:
        require(all(v.is_integer() for v in (lo, hi, initial)), f"Fractional integer control {result['name']}")
    if options:
        require(2 <= len(options) <= 4, f"Unexpected option arity for {result['name']}")
        require(lo == 0 and hi == len(options) - 1 and initial.is_integer(),
                f"Invalid option values for {result['name']}")
        require(result["integer"], f"Option control must be integral: {result['name']}")
    return result


def read_scripts() -> list[dict]:
    menu = read_menu()
    require(len(menu) - 1 == EXPECTED_SCRIPT_COUNT, "The shared catalog must cover all 143 scripts")
    scripts = {
        script: {"id": script, "name": name, "implementation": "legacy", "controls": []}
        for script, name in menu.items() if 0 < script <= 74
    }
    require(len(scripts) == EXPECTED_LEGACY_COUNT, "Expected exactly 52 retained legacy scripts")

    binding_text = (ROOT / "src" / "ScriptParameters.inc").read_text(encoding="utf-8")
    pattern = r'SCRIPT_PARAMETER\(\s*(\d+)\s*,\s*(\w+)\s*,\s*("(?:\\.|[^"\\])*")\s*,\s*([^,]+),\s*([^,]+),\s*([^)]+)\)'
    for match in re.finditer(pattern, binding_text):
        script, kind = int(match[1]), match[2]
        if script == 0 or kind == "ScriptSeed":
            continue  # Shared latch fields and retired seed slots have no script bank.
        require(script in scripts, f"Legacy control belongs to an unavailable script: {script}")
        require(kind in FIELD_NAMES, f"Unknown legacy runtime field: {kind}")
        raw = {
            "name": json.loads(match[3]),
            "min": float(match[4]), "max": float(match[5]), "default": float(match[6]),
            "integer": kind in ("ScriptLength", "ScriptDirection"),
            "unit": "frames" if kind == "ScriptLength" else "%" if kind in ("ScriptPercent", "ScriptFeedback") else "",
        }
        if kind == "ScriptDirection":
            require(script in (37, 38), "Unknown displacement direction option")
            raw["options"] = ["Right", "Left"] if script == 37 else ["Up", "Down"]
        scripts[script]["controls"].append(control(raw, field=FIELD_NAMES[kind], native_index=-1))
    require(sum(len(script["controls"]) for script in scripts.values()) == 38,
            "Expected exactly 38 visible legacy controls, excluding fixed seeds")

    native_rows = []
    for filename in ("native_scripts_a.json", "native_scripts_b.json"):
        native_rows += json.loads((DATA / filename).read_text(encoding="utf-8"))
    require(len(native_rows) == EXPECTED_NATIVE_COUNT, "Expected exactly 91 Direct/Stateful scripts")
    for row in native_rows:
        script = 100 + int(row["idea"])
        require(row["effort"] in ("Direct", "Stateful"), "Engine scripts may not enter the shared catalog")
        require(script not in scripts, f"Duplicate script definition {script}")
        name = menu[script]
        scripts[script] = {
            "id": script, "name": name, "implementation": "native",
            "controls": [control(c, field="Native", native_index=i) for i, c in enumerate(row["controls"])],
        }
    require(set(scripts) == set(menu) - {0}, "Incomplete shared-control coverage")
    return [scripts[script] for script in sorted(scripts)]


def main() -> None:
    scripts = read_scripts()
    # Each family has one physical range and rounding policy. Repeated uses
    # within a Mod need independent slots. Option labels follow the binding.
    families = collections.defaultdict(lambda: collections.defaultdict(list))
    bit_controls = next(s["controls"] for s in scripts if s["id"] == BIT_PLANES)
    for script in scripts:
        controls = script["controls"]
        if script["id"] == BIT_PLANES:
            # Reproduce the historical pool allocation before appending dedicated
            # controls. The former defaults/order determine other Mods' slot IDs.
            by_name = {c["name"]: c for c in controls}
            controls = [dict(by_name[name], initial=value) for name, value in
                        (("Low Bit", 2.0), ("High Bit", 5.0), ("Bit Action", 0.0))]
        for ordinal, control in enumerate(controls):
            family = (control["minimum"], control["maximum"], control["integer"],
                      bool(control["options"]), control["name"] if control["name"] in
                      ("Histogram", "Temporal Smooth") else "")
            control["ordinal"] = ordinal
            control["script"] = script["id"]
            families[family][script["id"]].append(control)

    # The nth copy of a default benefits each Mod using it n or more times.
    # First cover the widest simultaneous layout in every family, then assign
    # spare slots where they preserve the most original reset values.
    defaults = collections.defaultdict(list)
    extras = []
    for family, by_script in families.items():
        scores = collections.Counter()
        for script, controls in by_script.items():
            seen = collections.Counter()
            for c in controls:
                initial = c["initial"]
                seen[initial] += 1
                # Keep the legacy defaults and avoid a neutral 0-degree reset
                # on the two native vector-rotation Mods.
                priority = script <= 74 or (family[:2] == (-360,360) and initial in (90,180))
                scores[(initial, seen[initial])] += 1000 if priority else 1
        ranked = sorted(scores, key=lambda pair: (-scores[pair], pair))
        required = max(map(len, by_script.values()))
        defaults[family] = [initial for initial, occurrence in ranked[:required]]
        extras.extend((scores[pair], family, pair) for pair in ranked[required:])
    required = sum(map(len, defaults.values()))
    require(required <= LEGACY_POOL_SIZE, "Real ranges exceed bay budget")
    for _, family, (initial, occurrence) in sorted(extras, key=lambda x: (-x[0], x[1:]))[:LEGACY_POOL_SIZE-required]:
        defaults[family].append(initial)

    slots = []
    for family, by_script in families.items():
        bank = [(initial, []) for initial in defaults[family]]
        for controls in by_script.values():
            free = list(range(len(bank)))
            unmatched = []
            for control in controls:
                index = next((i for i in free if bank[i][0] == control["initial"]), None)
                if index is None:
                    unmatched.append(control)
                else:
                    bank[index][1].append(control)
                    free.remove(index)
            for control in unmatched:
                index = min(free, key=lambda i: abs(bank[i][0] - control["initial"]))
                bank[index][1].append(control)
                free.remove(index)
        slots.extend(bank)
    # Put commonly early controls first while keeping addresses reproducible.
    slots.sort(key=lambda item: sum(c["ordinal"] for c in item[1]) / len(item[1]))
    # Keep the older physical slots for their other owners. Each new slot
    # has exactly one owner, matching host reset and first-use values.
    slots = [(initial, [c for c in owners if c["script"] != BIT_PLANES])
             for initial, owners in slots]
    require(all(owners for _, owners in slots), "Retired ownership left an empty shared slot")
    for ordinal, c in enumerate(bit_controls):
        c.update(ordinal=ordinal, script=BIT_PLANES)
        slots.append((c["initial"], [c]))
    for index, (_, owners) in enumerate(slots):
        for control in owners:
            control["slot"] = index
    bases, parameter_count, _ = host_layout(len(slots))
    for script in scripts:
        fields = script["controls"]
        require(len({c["slot"] for c in fields}) == len(fields), "Aliased simultaneous controls")

    bindings = [c for s in scripts for c in s["controls"]]
    options = sorted({tuple(c["options"]) for c in bindings if c["options"]})
    def options_name(c):
        return "kOptions" + str(options.index(tuple(c["options"]))) if c["options"] else "nullptr"

    lines = ["// Generated by scripts/generate_shared_controls.py."]
    for i, labels in enumerate(options):
        lines.append(f"constexpr const char* kOptions{i}[] = {{" + ", ".join(map(c_string,labels)) + "};")
    lines.append("constexpr SharedControlSpec kSharedControls[] = {")
    for index, (initial, owners) in enumerate(slots):
        c = owners[0]
        registered = f"B1 {c['name']}" if c["script"] == BIT_PLANES else f"B1 Slot {index+1}"
        lines.append("    {" + ", ".join((c_string(registered), number(c["minimum"]),
                     number(c["maximum"]), number(initial), "true" if c["integer"] else "false",
                     str(len(c["options"])), options_name(c), "true" if len(owners)>1 else "false")) + "},")
    lines.append("};\nconstexpr SharedControlBinding kSharedBindings[] = {")
    for c in bindings:
        lines.append("    {" + ", ".join((str(c["script"]), str(c["slot"]), "SharedField::"+c["field"],
                     str(c["native_index"]), c_string(c["name"]), c_string(c["unit"]), options_name(c), number(c["initial"]))) + "},")
    lines.append("};")
    maximum_script = max(s["id"] for s in scripts)
    starts, counts = [0]*(maximum_script+1), [0]*(maximum_script+1)
    start = 0
    for script in scripts:
        starts[script["id"]] = start
        counts[script["id"]] = len(script["controls"])
        start += len(script["controls"])
    for name, values in (("Starts",starts),("Counts",counts)):
        lines.append(f"constexpr unsigned kShared{name}[] = {{")
        for offset in range(0,len(values),16):
            lines.append("    "+", ".join(map(str, values[offset:offset+16]))+",")
        lines.append("};")
    write_if_changed(DATA / "SharedScriptCatalog.inc", "\n".join(lines)+"\n")
    counts_text = ["#pragma once", "// Generated by scripts/generate_shared_controls.py.",
                   f"#define ISO_SHARED_PARAMETER_COUNT {len(slots)}",
                   f"#define ISO_SHARED_BINDING_COUNT {len(bindings)}",
                   f"#define ISO_SHARED_MAX_CONTROLS {max(len(s['controls']) for s in scripts)}",
                   f"#define ISO_SHARED_MAX_SCRIPT_ID {maximum_script}",
                   f"#define ISO_SHARED_HOST_PARAMETER_COUNT {parameter_count}",
                   *(f"#define ISO_SHARED_BAY{n}_BASE {base}" for n, base in enumerate(bases, 1))]
    write_if_changed(DATA / "SharedScriptCounts.h","\n".join(counts_text)+"\n")
    table = io.StringIO()
    rows = csv.writer(table, lineterminator="\n")
    rows.writerow(["Mod", "Control", "Minimum", "Maximum", "Unit", "Original default", "Bay reset", "Slot", *(f"Bay {bay + 1} ID" for bay in range(BAY_COUNT))])
    for s in scripts:
        for c in s["controls"]:
            rows.writerow([s["name"], c["name"], c["minimum"], c["maximum"], c["unit"], c["initial"],
                           slots[c["slot"]][0], c["slot"]+1,
                           *(base + c["slot"] for base in bases)])
    write_if_changed(DOCS / "MOD_BAY_RANGES.csv", table.getvalue())


if __name__ == "__main__":
    main()
