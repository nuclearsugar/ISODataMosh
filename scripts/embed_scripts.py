#!/usr/bin/env python3
"""Embed the pinned upstream collection and its documented host adapters.

The vendored originals are never edited. catalog_ids.json preserves saved IDs.
Run from any directory; no network or optional Python package is required.
"""
from pathlib import Path
import hashlib
import json
import re
from textwrap import indent

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / "third_party/ffglitch-scripts"
OUT = ROOT / "src/scripts"
LOCK = json.loads((ROOT / "third_party/ffglitch-scripts.lock.json").read_text())

def classify(path, text):
    if "export function glitch_frame" in text:
        return "MOTION", "mv", ""
    return None

def single_frame_burst(stem, text):
    """Extend the fifteen formerly single-frame Random scripts at their existing gate."""
    text = text.replace("export function ", "function ")
    text = text.replace("function glitch_frame(frame)", "function glitch_frame(frame, writeVectors)")
    gate_draw = "var do_or_not = Math.random() * 100;"
    if text.count(gate_draw) != 1:
        raise ValueError(f"Unrecognized single-frame trigger draw in {stem}")
    text = text.replace("    " + gate_draw + "\n", "")
    text = text.replace("do_or_not > threshold", "__iso_gate(frame)")
    text = text.replace("Math.random()", "random()")
    # Keep the automatic RNG in step during a hold. The three per-vector
    # randomizers still draw their samples, without allocating or editing a grid.
    field = "const fwd_mvs = frame.mv?.forward;"
    if text.count(field) != 1:
        raise ValueError(f"Missing vector field in {stem}")
    edit_body = text.split(field, 1)[1].split("function __iso_update", 1)[0]
    draws = edit_body.count("random()")
    if draws and ("fwd_mvs.forEach" not in edit_body or draws > 2):
        raise ValueError(f"Unrecognized per-vector draw sequence in {stem}")
    advance = "fwd_mvs.forEach(() => { " + " ".join(["random();"] * draws) + " }); " if draws else ""
    guard = re.search(r"if\s*\(\s*!fwd_mvs\s*\)\s*return;", text[text.index(field):])
    if not guard:
        raise ValueError(f"Missing forward-field guard in {stem}")
    insert = text.index(field) + guard.end()
    text = text[:insert] + "\n        if (!writeVectors) { " + advance + "return; }" + text[insert:]
    gate = (OUT / "adapters/single_frame_gate.js").read_text()
    exports = "return {setup, update: __iso_update, run: glitch_frame};"
    wrapper = (OUT / "adapters/held_burst.js").read_text()
    return "function makeBurst(manual, random) {\n" + indent(text + "\n" + gate + "\n" + exports, "    ") + "\n}\n" + wrapper

def held_random_script(stem, text):
    """Adapt the gate. Keep each pinned script's original vector operation."""
    gate = "do_or_not > threshold"
    if text.count(gate) != 1:
        raise ValueError(f"Unrecognized random gate in {stem}")
    if "var TRIGGERED" not in text:
        return single_frame_burst(stem, text)

    # A second copy of the small burst state lets automatic events start and
    # expire under a hold. Only the selected clock writes the motion field.
    text = text.replace("export function ", "function ")
    text = text.replace("function glitch_frame(frame)", "function glitch_frame(frame, writeVectors)")
    text = text.replace("Math.random()", "random()")
    # The native scheduler starts every customized burst. Re-arm the original
    # effect state on its first frame, including consecutive gapless bursts.
    entry = "function glitch_frame(frame, writeVectors)\n{"
    if text.count(entry) != 1:
        raise ValueError(f"Missing temporal entry point in {stem}")
    text = text.replace(entry, entry + "\n    if (!manual && __iso_controls?.customize && __iso_controls.burstFrame === 1) TRIGGERED = 0;")
    text = text.replace(gate, f"(manual || (__iso_controls?.customize ? __iso_controls.burstFrame === 1 : {gate}))")
    text = text.replace("frameCount <= nFrames", "(manual || __iso_controls?.customize || frameCount <= nFrames)")
    text = text.replace("if(count >= nFrames)", "if(!manual && !__iso_controls?.customize && count >= nFrames)")
    if stem == "dd_RandomDamage(twitch)":
        text = text.replace("if ( frameCount ==", "if ( (manual ? frameCount % 2 : frameCount) ==")
    elif stem in ("dd_RandomDamage(progDisplaceX)", "dd_RandomDamage(progDisplaceY)"):
        # Sample the direction at the start, but read live Amount on each
        # manual frame, including when the note began at Amount zero.
        text = text.replace("DISPLACE = random() * MAGNITUDE;",
                            "DISPLACE = random() * (manual ? 1 : MAGNITUDE);")
        text = text.replace("doDISPLACE += DISPLACE;",
                            "doDISPLACE += DISPLACE * (manual ? MAGNITUDE : 1);")
        # At zero, stop applying the accumulated displacement immediately.
        text = text.replace("(doDISPLACE);", "(manual && MAGNITUDE === 0 ? 0 : doDISPLACE);")

    # The temporal scripts' vector operations are read/write only. Guard this
    # region alone so initialization, random draws and frame counters still run
    # when the automatic clock is covered by a manual gesture.
    start = text.index('        frame.mv.overflow = "truncate";')
    end = re.search(r"^        (?:frameCount|count)\+\+;|^    }(?:else\{)?$", text[start:], re.M)
    if end is None:
        raise ValueError(f"Unrecognized burst body in {stem}")
    stop = start + end.start()
    body = text[start:stop].rstrip()
    if not re.search(r"fwd_mvs\.(?:forEach|mul|assign|swap_hv|add_)", body):
        raise ValueError(f"Missing vector operation in {stem}")
    text = text[:start] + "        if (writeVectors) {\n" + indent(body, "    ") + "\n        }\n" + text[stop:]
    exports = "return {setup, update: __iso_update, run: glitch_frame};"
    wrapper = (OUT / "adapters/held_burst.js").read_text()
    return "function makeBurst(manual, random) {\n" + indent(text + "\n" + exports, "    ") + "\n}\n" + wrapper

def adapters(path, original, kind):
    text = original
    stem = Path(path).stem
    gravity_scripts = {
        "dd_gravity": (False, False),
        "dd_antiGravity": (False, True),
        "dd_RandomDamage(grav)": (True, False),
        "dd_RandomDamage(antiGrav)": (True, True),
    }
    if stem in gravity_scripts:
        random, invert = gravity_scripts[stem]
        # Keep an untouched-algorithm entry point for upstream parity checks.
        text, count = re.subn(r"export function glitch_frame\(",
                              "function __iso_original_glitch_frame(", text)
        if count != 1:
            raise ValueError(f"Unexpected gravity entry point: {path}")
        adapter = (OUT / "adapters/gravity.js").read_text()
        adapter = adapter.replace("@RANDOM@", str(random).lower())
        adapter = adapter.replace("@INVERT@", str(invert).lower())
        return text + "\n" + adapter, (["RANDOM"] if random else ["AMOUNT"]), [
            "Random gravity uses its original fixed force (+/-5)" if random else "Amount scales instant gravity (+/-10)",
            "Keep fractional vertical history until integer motion-vector output",
            "Keep manual and automatic gravity histories independent",
            "Preserve upstream masks, frame cadence and random draws; uncustomized path retains original algorithm",
        ]
    masks = set()
    changes = []
    custom = []
    declarations = []
    def knob(var, expression, mask):
        nonlocal text
        masks.add(mask)
        text, count = re.subn(r"(?m)^const (" + re.escape(var) + r"\s*=)", r"let \1", text)
        if count:
            changes.append(f"Make {var} mutable for optional host customization")
        inputs = sorted(set(re.findall(r"p\.([A-Za-z_][A-Za-z_0-9]*)", expression)))
        changed = " || ".join(f"q.{field} !== p.{field}" for field in inputs)
        custom.append(f"if (!q || !q.customize" + (f" || {changed}" if changed else "") + f") {var} = {expression};")
    if "Math.random" in original:
        masks.add("RANDOM")
    if "dd-glitch-assist" in path:
        if "/random_damage/" in path:
            if "RandomN)" not in path and re.search(r"(?:var|let) MAGNITUDE\s*=", original):
                knob("MAGNITUDE", "Math.abs(p.amount)", "AMOUNT")
            if "let multiplier" in original:
                knob("multiplier", "p.amount", "AMOUNT")
            if stem in ("dd_RandomDamage(zoom)", "dd_RandomDamage(shear)"):
                knob("ZOOM", "p.amount", "AMOUNT")
            if stem == "dd_RandomDamage(randomZoom)":
                masks.add("AMOUNT")
                text = text.replace("ZOOM = Math.random() * 100;", "ZOOM = Math.random() * (__iso_controls?.customize ? Math.abs(__iso_controls.amount) : 100);")
                changes.append("Expose the original random zoom magnitude as optional Amount")
        else:
            variables = {
                "tail_length": ("p.lengthFrames", "LENGTH"),
                "delay": ("p.lengthFrames", "LENGTH"),
                "frames_per_phase": ("p.lengthFrames", "LENGTH"),
                "gravity": ("p.amount", "AMOUNT"),
                "zspeed": ("p.amount", "AMOUNT"),
                "ZOOM": ("p.amount", "AMOUNT"),
                "randomness": ("Math.abs(p.amount)", "AMOUNT"),
                "movement_threshold": ("Math.abs(p.threshold)", "THRESHOLD"),
                "SOME_PERCENTAGE": ("(100-p.percent)/100", "PERCENT"),
                "feedback": ("Math.max(0.000001,p.feedback)", "FEEDBACK"),
                "MULTIPLE": ("p.amount", "AMOUNT"),
            }
            if stem in ("dd_doubleSpeed", "dd_MultiplyFastest", "dd_MultiplySlowest"):
                if stem == "dd_doubleSpeed":
                    op = "fwd_mvs.mul(2, 2);"
                    bulk = "fwd_mvs.mul(MULTIPLE, MULTIPLE);"
                    each = "fwd_mvs.forEach("
                    declarations.append("let MULTIPLE = 2;")
                    knob("MULTIPLE", "p.amount", "AMOUNT")
                    changes.append("Apply Speed Amt to every forward motion vector; default multiplier is 2")
                else:
                    del variables["tail_length"]  # Declared by these scripts but never read.
                    op = bulk = "fwd_mvs.mul(MV(MULTIPLE, MULTIPLE), mask);"
                    each = "fwd_mvs.maskedForEach(mask, "
                    changes.append("Apply Amount to the vectors selected by Percent, including fractional multipliers")
                if text.count(op) != 1:
                    raise ValueError(f"Missing speed multiplier operation in {path}")
                # The bulk operation takes integer factors. For fractional amounts
                # scale each component before writing to the integer motion field.
                text = text.replace(op, f"""if (Number.isInteger(MULTIPLE)) {{
        {bulk}
    }} else {{
        {each}mv => {{
            mv[0] *= MULTIPLE;
            mv[1] *= MULTIPLE;
        }});
    }}""")
            for var, (expr, mask) in variables.items():
                if re.search(r"(?m)^(?:var|let|const) " + var + r"\s*=", original):
                    knob(var, expr, mask)
            if "let bias" in original:
                custom.append("bias = randomness/2;")
            if "let divisor" in original:
                custom.append("divisor = 1/feedback;")
    # Windowed effects keep observing selected input while bypassed. Stop at
    # the write stage; the C bridge also skips exporting the unused JS frame.
    warm_gate = "(__iso_controls?.deactivated && !__iso_controls.triggerHeld)"
    window_writes = {
        "RP_average": "if ( prev_fwd_mvs.length != tail_length )",
        "dd_delay": "if ( prev_fwd_mvs.length != delay )",
        "dd_ringBuffer": "if ( prev_fwd_mvs.length != delay )",
        "dd_AverageBastard": "if ( prev_average_mvs.length == tail_length )",
        "dd_AverageBastard2": "if ( prev_average_mvs.length == tail_length )",
        "dd_BlurFastest": "if ( prev_fwd_mvs.length == tail_length )",
        "dd_BlurSlowest": "if ( prev_fwd_mvs.length == tail_length )",
    }
    if stem in window_writes:
        anchor = window_writes[stem]
        if text.count(anchor) != 1:
            raise ValueError(f"Missing warm-history write boundary in {path}")
        text = text.replace(anchor, f"if {warm_gate} return;\n    " + anchor)
        changes.append("Collect clean history on bypass without applying motion edits")
    if stem == "dd_ringBuffer":
        declarations.append("let __iso_clean_ring = [];")
        text = text.replace("prev_fwd_mvs.push(deep_copy);", "prev_fwd_mvs.push(deep_copy);\n"
                            "    __iso_clean_ring.push(deep_copy);\n"
                            "    if (__iso_clean_ring.length > delay) __iso_clean_ring.shift();")
        text = text.replace("prev_fwd_mvs[delay - 1].assign(delay_fwd_mvs);",
                            "prev_fwd_mvs[delay - 1] = delay_fwd_mvs;")
        custom.append("if (q && q.gestureEpoch !== p.gestureEpoch) prev_fwd_mvs = __iso_clean_ring.slice();")
    if stem == "dd_splitPhase":
        custom.append("if (q && q.gestureEpoch !== p.gestureEpoch) { phase = true; count = 0; }")
    if stem in ("dd_RandomDamage(displaceX)", "dd_RandomDamage(displaceY)"):
        sample = "DISPLACE = Math.random() * MAGNITUDE;"
        if text.count(sample) != 1:
            raise ValueError(f"Missing displacement draw in {path}")
        text = text.replace(sample, sample + "\n        if (__iso_controls?.reverseDisplacement) DISPLACE = -DISPLACE;")
        changes.append("Select the sign of the existing random displacement sample")
    if custom or "/random_damage/" in path:
        declarations.append("let __iso_controls = null;")
        body = ["const q=__iso_controls;"]
        if custom:
            body += ["if (p.customize) {", *custom, "}"]
        body += ["__iso_controls=p;"]
        text += "\n// ISO Datamosh host adapter; upstream file remains unchanged.\n" + "\n".join(declarations) + "\nexport function __iso_update(p) {\n" + "\n".join(body) + "\n}\n"
    if "/random_damage/" in path:
        text = held_random_script(stem, text)
        changes.append("Manual hold overrides the random gate and duration; automatic timing continues")
    return text, sorted(masks), changes

def cstr(value):
    return json.dumps(value, ensure_ascii=False)

def main():
    sources = {}
    effects = {}
    for item in LOCK["files"]:
        p = SOURCES / item["path"]
        raw = p.read_bytes()
        if hashlib.sha256(raw).hexdigest() != item["sha256"]:
            raise SystemExit(f"Pinned source was modified: {item['path']}")
        if "dd-glitch-assist-scriptsv10/" in item["path"] and p.suffix == ".js":
            text = raw.decode("utf-8")
            sources[item["path"]] = text
            kind = classify(item["path"], text)
            if kind:
                effects[item["path"]] = kind
    ids_file = OUT / "catalog_ids.json"
    ids = json.loads(ids_file.read_text()) if ids_file.exists() else sorted(effects)
    if set(ids) != set(effects):
        missing = set(ids) - set(effects)
        if missing:
            raise SystemExit(f"Existing script IDs disappeared: {missing}")
        ids.extend(sorted(set(effects) - set(ids)))
    ids_file.write_text(json.dumps(ids, indent=2) + "\n")
    options = (ROOT / "src/ScriptOptions.inc").read_text()
    # Native additions have independent source/metadata and IDs >=100.
    active = {int(v) for v in re.findall(r"^SCRIPT_OPTION\((\d+),", options, re.M) if 0 < int(v) < 100}
    if not active or max(active) > len(ids):
        raise ValueError("Script menu contains an unknown catalog ID")
    lines = ["/* Generated by scripts/embed_scripts.py. Do not edit. */"]
    manifest = []
    source_rows = []
    effect_rows = []
    for index, (path, original) in enumerate(sorted(sources.items())):
        if path in effects and ids.index(path) + 1 not in active:
            continue
        kind = effects.get(path)
        adapted, masks, changes = adapters(path, original, kind[0]) if kind else (original, [], [])
        lines.append(f"static const char iso_source_{index}[] =")
        lines.extend("    " + cstr(line) for line in adapted.splitlines(keepends=True))
        lines.append(";")
        source_rows.append(f"    {{ {cstr(path)}, iso_source_{index}, sizeof(iso_source_{index})-1 }},")
        if kind:
            sid = ids.index(path) + 1
            if "dd-glitch-assist" in path:
                group = {"instant_damage":"DD Instant", "random_damage":"DD Random", "selective_damage":"DD Selective"}[Path(path).parent.name]
            stem = Path(path).stem
            name = stem.replace("dd_RandomDamage(", "").rstrip(")") if group=="DD Random" else stem
            name = re.sub(r"^(dd_|RP_)", "", name).replace("_", " ")
            changes = [*changes, "Automatic triggering uses the shared Latch Random and Latch Burst"]
            mask = " | ".join("ISO_CTL_"+m for m in masks) or "0"
            effect_rows.append((sid, f"    [{sid}] = {{ {sid}, {cstr(path)}, {cstr(name)}, {cstr(group)}, ISO_SCRIPT_{kind[0]}, {cstr(kind[1])}, {mask} }},"))
            manifest.append({"id":sid,"path":path,"kind":kind[0],"group":group,"name":name,"feature":kind[1],"pixel_format":kind[2],"controls":masks,"adapter_changes":changes,"original_sha256":hashlib.sha256(original.encode()).hexdigest()})
    lines += [f"enum {{ ISO_ACTIVE_SCRIPT_COUNT = {len(effect_rows)} }};", "static const EmbeddedSource iso_sources[] = {", *source_rows, "};", "static const IsoScriptInfo iso_profiles[] = {", *[s for _,s in sorted(effect_rows)], "};"]
    (OUT / "ScriptCatalog.inc").write_text("\n".join(lines)+"\n")
    (OUT / "catalog_manifest.json").write_text(json.dumps({"upstream_commit":LOCK["commit"],"effects":sorted(manifest,key=lambda e:e["id"])},indent=2)+"\n")
    print(f"Embedded {len(source_rows)} source modules and {len(effect_rows)} effect entries")

if __name__ == "__main__":
    main()
