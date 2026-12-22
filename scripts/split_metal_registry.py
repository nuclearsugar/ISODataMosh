"""Split only the raw string storage in the generated Metal registry for low-memory builds."""
import re
import sys
from pathlib import Path


def split(source, output, count):
    data = source.read_bytes()
    output.mkdir(exist_ok=True, parents=True)
    # Use exact byte slices so the driver receives the original shader text.
    definition = re.compile(rb'^static const char (\w+)\[\]=R"(ISO_METAL_\w+)\(.*?\)\2";', re.M | re.S)
    matches = list(definition.finditer(data))
    if len(matches) != 291 or len({m[1] for m in matches}) != len(matches):
        raise ValueError("Review the updated Metal shader registry before splitting")
    pieces = [bytearray(b"namespace iso::metal::storage {\n") for _ in range(count)]
    declarations = []
    for item in sorted(matches, key=lambda m: m.end() - m.start(), reverse=True):
        part = min(pieces, key=len)
        part.extend(b"extern " + item[0][len(b"static "):] + b"\n")
        declarations.append(b"extern const char " + item[1] + b"[];\n")
    for i, part in enumerate(pieces):
        (output / f"strings-{i}.cpp").write_bytes(part + b"}\n")
    head = b"namespace iso::metal::storage {\n" + b"".join(declarations) + b"}\n"
    registry = definition.sub(lambda m: b"using storage::" + m[1] + b";", data)
    (output / "registry.cpp").write_bytes(head + registry)
    print(f"Split {len(matches)} Metal strings into {count} translation units")


if __name__ == "__main__":
    split(Path(sys.argv[1]), Path(sys.argv[2]), int(sys.argv[3]))
