#!/usr/bin/env python3
"""Fail if a compute GL call or version flag can silently use shared GLEW state."""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
files = [*root.glob('*.cpp'), *root.glob('mods/*.cpp'), root / 'mods/legacy/GpuLegacyMods.cpp', *root.glob('windows/*Compiler.cpp')]
header = (root / 'windows/WindowsGLDispatch.hpp').read_text()
remap = (root / 'windows/WindowsComputeRemap.hpp').read_text()
loader = (root / 'windows/WindowsGLDispatch.cpp').read_text()
used = set()
flags = set()
for path in files:
    source = path.read_text()
    source = re.sub(r'//[^\n]*|/\*.*?\*/', '', source, flags=re.S)
    used.update(re.findall(r'\bgl[A-Z]\w*\s*(?=\()', source))
    flags.update(re.findall(r'\bGLEW_[A-Z_0-9]+\b', source))
used -= {'glXGetProcAddressARB', 'glGetProcAddress'}
errors = []
for name in sorted(used):
    name = name.strip()
    member = name[2:]
    if not re.search(r'\b' + member + r'\s*=\s*nullptr', header):
        errors.append(f'{name}: missing context-private field')
    if not re.search(r'#define\s+' + name + r'\s+\(::iso::windows::computeDispatch\(\)\.' + member + r'\)', remap):
        errors.append(f'{name}: missing context-private remap')
    if f'ISO_LOAD({member}, "{name}")' not in loader:
        errors.append(f'{name}: missing context-private resolver')
for flag in sorted(flags):
    if f'#define {flag} (::iso::windows::computeDispatch().' not in remap:
        errors.append(f'{flag}: unisolated GLEW capability flag')
# The scheduling change deliberately suppresses both poll wake-ups. Keep
# the actual submission signal and the single nonblocking output poll.
worker = (root / "windows/WindowsGpuWorker.cpp").read_text()
def body(first, last):
    return worker.split("WindowsGpuWorker::" + first + "(",1)[1].split("WindowsGpuWorker::" + last + "(",1)[0]
poll = body("pollEffective","markPresented")
if re.search(r"wake\s*\.\s*notify_|retryCaptureLock",poll) or "std::try_to_lock" not in poll:
    errors.append("pollEffective must neither wake the input worker nor retry its lock")
if "retryCaptureLock(lock)" not in body("acquireInput","submit"):
    errors.append("Input acquisition no longer uses the tested retry policy")
if "wake.notify_one()" not in body("submit","cancelInput"):
    errors.append("Actual input submission must wake the worker")
if errors:
    raise SystemExit('\n'.join(errors))
print(f'PASS: {len(used)} production compute GL calls and {len(flags)} capability flags use private context dispatch')
