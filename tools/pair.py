"""Recount paired stock study runs offline, without PCM data or game assets."""
import json
import struct
import sys
from pathlib import Path


def read_run(root):
    def load(name):
        return json.loads((root / name).read_text())

    metrics = load("metrics.json")
    play = load("playback_rep1.json")
    rep, = metrics["reps"]
    if (not metrics["handheld_720p"] or metrics["effective_mhz"] != [1020, 460.8, 1331.2]
            or not metrics["clock_samples"] or play["pixelpeek"]):
        raise ValueError("stock, mode or capture mismatch")
    data = (root / "swaps.bin").read_bytes()
    magic, _, _, count, overflow = struct.unpack_from("<8s4Q", data)
    if magic != b"GH3SWAP1" or overflow or len(data) != 40 + 16 * count:
        raise ValueError("invalid capture")
    start, end = (play["cue_tick_ns"] + play[k] * 1_000_000
                  for k in ("first_note_ms", "last_note_ms"))
    ticks = [tick for tick, _, status in struct.iter_unpack("<QII", data[40:])
             if start <= tick < end and status == 2]
    if not ticks or any(a >= b for a, b in zip(ticks, ticks[1:])):
        raise ValueError("missing or unordered frames")
    fps = round(len(ticks) * 1e9 / (end - start), 3)
    if (fps, len(ticks)) != (rep["fresh_fps"], rep["fresh_frames"]):
        raise ValueError("recount disagrees with stock analyzer")
    key = (metrics["nro_sha256"], play["song"], play["first_note_ms"],
           play["last_note_ms"], int((root / "delay_ms").read_text()))
    return key, dict(fps=fps, fresh=len(ticks), records=count)


if __name__ == "__main__":
    a, b = map(Path, sys.argv[1:])
    left, direct = read_run(a)
    right, chained = read_run(b)
    if left != right:
        raise ValueError("different executable, song, interval or replay offset")
    print(json.dumps(dict(direct=direct, launcher=chained,
                          delta_fps=round(chained["fps"] - direct["fps"], 3)), indent=2))
