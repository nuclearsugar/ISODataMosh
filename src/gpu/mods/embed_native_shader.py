#!/usr/bin/env python3
"""Embed checked-in native Mod math and shared gate shader, or verify copies."""
import argparse
from pathlib import Path
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument("--check",action="store_true")
args=parser.parse_args()
root=Path(__file__).resolve().parents[3]
folder=root/"shaders"/"mods"
source=(folder/"native.comp").read_text(encoding="utf-8")
body="\n".join((folder/name).read_text(encoding="utf-8") for name in ("common_math.glsl","native_math.glsl"))
source=source.replace("// ISO_NATIVE_MATH_INCLUDE",body)
source=source.replace("// ISO_NATIVE_PARALLEL_INCLUDE",(folder/"native_parallel.glsl").read_text(encoding="utf-8"))
outputs={folder/"native.glsl.inc":source,folder/"runtime_gate.glsl.inc":(folder/"runtime_gate.comp").read_text(encoding="utf-8")}
# Keep the canonical source (including the Metal registry input) unchanged.
# NVIDIA 565.90 rejected the unrolled stores into the runtime-sized SSBO at
# link time. Give the Windows compiler an exact extent and constant lvalues.
# The first word is the reset marker; it was set to 1 immediately after zeroing.
def replace_once(text, old, new):
    if text.count(old) != 1:
        raise SystemExit("Review native Windows shader transformation: " + old)
    return text.replace(old, new, 1)

windows = replace_once(source, "buffer Metadata {uint metadata[];};",
                        "buffer Metadata {uint metadata[32];};")
stores = "\n".join(f"    metadata[{i}]={int(i == 0)}u;" for i in range(32))
windows = replace_once(windows, "for(int k=0;k<32;++k)metadata[k]=0u;metadata[0]=1u;",
                       "\n" + stores + "\n")
outputs[folder.parent/"windows"/"native.glsl.inc"] = windows
failed=False
for path,text in outputs.items():
    expected=('R"GLSL('+text+')GLSL"\n').encode("utf-8")
    if args.check:
        if not path.exists() or path.read_bytes()!=expected:
            print("Outdated embedded shader:",path)
            failed=True
    else:
        path.write_bytes(expected)
if failed:
    raise SystemExit(1)
if args.check:
    print("Native, Windows native and shared-gate embedded shader copies are current")
