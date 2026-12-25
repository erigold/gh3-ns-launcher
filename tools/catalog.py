"""Compile trusted translation resources to a typed, dependency-free catalog."""
import json
import sys
from pathlib import Path

KEYS = ("title start mode next target yes no ready missing invalid data blocked "
        "unavailable failed queued controls checking exit trace events").split()


def unique(pairs):
    result = {}
    for name, value in pairs:
        if name in result:
            raise ValueError(f"duplicate key {name}")
        result[name] = value
    return result


def compile_catalog(raw):
    values = json.loads(raw.decode("utf-8"), object_pairs_hook=unique)
    if not isinstance(values, dict) or set(values) != set(KEYS):
        raise ValueError("wrong catalog keys")
    literals = []
    for key in KEYS:
        value = values[key]
        if (not isinstance(value, str) or not value.strip() or not value.isprintable()
                or any(c in value for c in "{}") or len(value.encode()) > 76):
            raise ValueError(f"invalid diagnostic string {key}")
        literals.append(json.dumps(value, ensure_ascii=False))
    return ("#pragma once\n#include <array>\nnamespace app {\n"
            "enum class Key {" + ",".join(KEYS) + "};\n"
            "using Catalog = std::array<const char*, " + str(len(KEYS)) + ">;\n"
            "inline constexpr Catalog english{{" + ",\n".join(literals) + "}};\n"
            "inline const char* text(Key key, const Catalog& locale = english) {\n"
            "    auto i = static_cast<unsigned>(key);\n"
            "    return locale[i] && *locale[i] ? locale[i] : english[i];\n}\n}\n")


if __name__ == "__main__":
    Path(sys.argv[2]).write_text(compile_catalog(Path(sys.argv[1]).read_bytes()), encoding="utf-8")
