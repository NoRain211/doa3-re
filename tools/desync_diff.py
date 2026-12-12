#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare both players' desync dumps from one session (private/play-logs/desync-*.bin).

    python tools/desync_diff.py mine.bin theirs.bin

Each runner writes its dump when a session's desync check fails, and once a boot
when the frame-1 check differs (recomp-runtime/netplay_desync_dump.cpp). For each
check frame both dumps hold, this prints the guest address runs of the pages whose
masked hashes differ; when both images are of the same frame, it prints the exact
byte runs that differ inside them.
"""
from pathlib import Path
import struct
import sys

# RecompDesyncLog::writeDump's format v1: magic, version, report only, player, current frame,
# compared frame, local hash, peer frame, peer hash, rollbacks, build digest, RAM size, page size,
# ignored count, record count, image frame.
HEADER = struct.Struct("<4sIIIIIQIQI64sIIIII")
MAX_RUNS = 64  # per frame; a wholly different region would otherwise print thousands
SHOWN_BYTES = 16


def load(path):
    """A dump as a dict; records maps each check frame to (hash, page hashes)."""
    data = Path(path).read_bytes()
    if len(data) < HEADER.size:
        raise ValueError(f"{path}: too short for a desync dump")
    (magic, version, report_only, player, current, compared, local, peer_frame, peer_hash, rollbacks,
     digest, ram_size, page_size, ignored_count, record_count, image_frame) = HEADER.unpack_from(data)
    if magic != b"D3DS" or version != 1:
        raise ValueError(f"{path}: not a version 1 DOA3 desync dump")
    if page_size == 0 or ram_size % page_size != 0:
        raise ValueError(f"{path}: RAM size {ram_size} is not a whole number of {page_size}-byte pages")
    pages = ram_size // page_size
    at = HEADER.size
    flat = struct.unpack_from(f"<{2 * ignored_count}I", data, at)
    at += 8 * ignored_count
    ignored = list(zip(flat[0::2], flat[1::2]))
    if any(stop < start or stop > ram_size for start, stop in ignored):
        raise ValueError(f"{path}: invalid ignored range")
    records = {}
    for _ in range(record_count):
        if at + 12 + 8 * pages > len(data):
            raise ValueError(f"{path}: truncated in the check records")
        frame, combined = struct.unpack_from("<IQ", data, at)
        at += 12
        records[frame] = (combined, struct.unpack_from(f"<{pages}Q", data, at))
        at += 8 * pages
    image = None
    if image_frame:
        image = data[at:at + ram_size]
        if len(image) != ram_size:
            raise ValueError(f"{path}: truncated in the RAM image")
        at += ram_size
    if at != len(data):
        raise ValueError(f"{path}: {len(data) - at} bytes after the RAM image")
    return {"report_only": bool(report_only), "player": player, "current": current, "compared": compared,
            "local": local, "peer_frame": peer_frame, "peer_hash": peer_hash, "rollbacks": rollbacks,
            "digest": digest.rstrip(b"\0").decode("ascii", "replace"), "ram_size": ram_size,
            "page_size": page_size, "ignored": ignored, "records": records, "image_frame": image_frame,
            "image": image}


def page_runs(mine, theirs, page_size):
    """(address, length) of each run of consecutive pages whose hashes differ."""
    found, start = [], None
    for page, (a, b) in enumerate(zip(mine, theirs)):
        if a != b and start is None:
            start = page
        elif a == b and start is not None:
            found.append((start * page_size, (page - start) * page_size))
            start = None
    if start is not None:
        found.append((start * page_size, (len(mine) - start) * page_size))
    return found


def byte_runs(a, b, page_size):
    """(address, length) of each run where the equal-length images a and b differ, page by page."""
    found, start = [], None
    for base in range(0, len(a), page_size):
        if a[base:base + page_size] == b[base:base + page_size]:
            if start is not None:
                found.append((start, base - start))
                start = None
            continue
        for i in range(base, base + page_size):
            if a[i] != b[i] and start is None:
                start = i
            elif a[i] == b[i] and start is not None:
                found.append((start, i - start))
                start = None
    if start is not None:
        found.append((start, len(a) - start))
    return found


def diff(mine, theirs, out=print):
    """Prints the shared check frames' differences; returns how many frames differ, or None with none shared."""
    if mine["digest"] != theirs["digest"]:
        raise ValueError(f"different builds: {mine['digest'] or '(none)'} and {theirs['digest'] or '(none)'}")
    if (mine["ram_size"], mine["page_size"], mine["ignored"]) != \
            (theirs["ram_size"], theirs["page_size"], theirs["ignored"]):
        raise ValueError("different RAM layouts or ignored ranges: the dumps hash different guest RAM")
    for name, dump in (("mine", mine), ("theirs", theirs)):
        kind = "frame-1 report" if dump["report_only"] else "desync"
        out(f"{name}: player {dump['player']}, {kind} at frame {dump['current']}, compared frame "
            f"{dump['compared']}, {dump['rollbacks']} rewinds, frames {sorted(dump['records'])}, "
            f"image of frame {dump['image_frame'] or '(none)'}")
    shared = sorted(set(mine["records"]) & set(theirs["records"]))
    if not shared:
        out("no check frame is in both dumps")
        return None
    differing = 0
    for frame in shared:
        combined, pages = mine["records"][frame]
        their_combined, their_pages = theirs["records"][frame]
        found = page_runs(pages, their_pages, mine["page_size"])
        out(f"frame {frame}: {'same' if not found else 'differs'} "
            f"(hash {combined:016x} mine, {their_combined:016x} theirs)")
        differing += bool(found)
        for address, length in found[:MAX_RUNS]:
            out(f"  pages {address:#010x} - {address + length - 1:#010x}, {length} bytes")
        if len(found) > MAX_RUNS:
            out(f"  ... {len(found) - MAX_RUNS} more runs")
    image = mine["image"]
    if image is None or theirs["image"] is None or mine["image_frame"] != theirs["image_frame"]:
        out("no RAM image of the same frame in both dumps; byte runs need one")
        return differing
    found = byte_runs(image, theirs["image"], mine["page_size"])
    out(f"image of frame {mine['image_frame']}: {len(found)} differing byte runs")
    for address, length in found[:MAX_RUNS]:
        shown = min(length, SHOWN_BYTES)
        out(f"  {address:#010x} - {address + length - 1:#010x}, {length} bytes: "
            f"{image[address:address + shown].hex(' ')} mine, "
            f"{theirs['image'][address:address + shown].hex(' ')} theirs")
    if len(found) > MAX_RUNS:
        out(f"  ... {len(found) - MAX_RUNS} more runs")
    return differing


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 2:
        raise SystemExit(__doc__)
    try:
        differing = diff(load(argv[0]), load(argv[1]))
    except (OSError, ValueError, struct.error) as error:
        raise SystemExit(f"desync_diff: {error}")
    return 0 if differing == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
