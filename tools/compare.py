"""Compare two private nxlink inventory logs, rejecting partial output."""
import argparse
import json
import re
from pathlib import Path


def inventory(path):
    records = {}
    lines = path.read_text().splitlines()
    if lines.count("BEGIN") != 1 or lines.count("COMPLETE") != 1:
        raise ValueError("incomplete or repeated inventory")
    for line in lines[lines.index("BEGIN")+1:lines.index("COMPLETE")]:
        match = re.fullmatch(r"FILE ([0-9a-f]{64}) (\d+) (sdmc:/.*)", line)
        if match:
            digest, size, name = match.groups()
            value = {"bytes": int(size), "sha256": digest}
        elif line.startswith("ABSENT sdmc:/"):
            name, value = line[7:], None
        else:
            raise ValueError("malformed record")
        if name in records:
            raise ValueError("duplicate path")
        records[name] = value
    for name in ("gh3-nx.nro", "gh3.toml", "game/default.xex"):
        if not records.get("sdmc:/switch/gh3-nx/" + name):
            raise ValueError("missing installation file")
    return records


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    args = parser.parse_args()
    a, b = inventory(args.before), inventory(args.after)
    changed = sorted(k for k in a.keys() | b.keys() if a.get(k, False) != b.get(k, False))
    print(json.dumps(dict(before=a, after=b, changes=changed), indent=2, sort_keys=True))
    raise SystemExit(bool(changed))
