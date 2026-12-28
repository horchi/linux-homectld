#!/usr/bin/env python3
#
# Builds the file with the time zone borders of Europe for homectld (option 'Zeitzone aus GPS')
#
#  source: timezone-boundary-builder (https://github.com/evansiroky/timezone-boundary-builder),
#          data (c) OpenStreetMap contributors, ODbL - the zones with the same time since now are merged
#
#  homectld-update-timezones.py <output file> [<already loaded timezones-now.geojson.zip> <release>]
#
#  the source (80 MB JSON) is read as stream, only the clipped rings are kept in memory
#
#  format (little endian): "HCTZ0001", release char[16], west south east north int32, zone count uint32,
#    zone names char[40], ring count uint32, rings: zone index uint32, point count uint32, points lon lat int32
#    (all coordinates in 1/100000 degree)

import json
import math
import os
import re
import struct
import sys
import tempfile
import urllib.request
import zipfile

API = "https://api.github.com/repos/evansiroky/timezone-boundary-builder/releases/latest"
ASSET = "timezones-now.geojson.zip"
AGENT = {"User-Agent": "homectld"}
MAX_ZIP = 200 * 1000 * 1000

WEST, SOUTH, EAST, NORTH = -32.0, 27.0, 45.0, 72.0      # with Azores, Canary Islands, Iceland and Turkey
TOLERANCE = 100.0                                        # [m] accuracy of the simplified borders
METER = 111320.0                                         # [m] per degree


def download(target):
    with urllib.request.urlopen(urllib.request.Request(API, headers=AGENT), timeout=30) as r:
        release = json.load(r)

    url = next(a["browser_download_url"] for a in release["assets"] if a["name"] == ASSET)

    if not url.startswith("https://github.com/"):
        raise RuntimeError("unexpected download address")

    size = 0

    with urllib.request.urlopen(urllib.request.Request(url, headers=AGENT), timeout=30) as r:
        while chunk := r.read(1 << 20):
            size += len(chunk)
            if size > MAX_ZIP:
                raise RuntimeError("download too large")
            target.write(chunk)

    target.flush()
    return release["tag_name"]


def rings(stream):
    """yields (zone, [(lon, lat), ...]) for each ring of the GeoJSON"""
    token = re.compile(rb'"tzid"\s*:\s*"([^"]+)"|\[\s*(\[\s*-?[\d.][^\[\]]*\](?:\s*,\s*\[[^\[\]]*\])*)\s*\]')
    number = re.compile(rb'-?\d+(?:\.\d+)?(?:[eE][-+]?\d+)?')
    zone = None
    rest = b""

    while True:
        chunk = stream.read(4 << 20)
        data = rest + chunk
        # only up to the end of the last complete ring, the remainder comes with the next chunk
        end = len(data) if not chunk else data.rfind(b"]]") + 2

        if end < 2:
            rest = data
            continue

        for m in token.finditer(data, 0, end):
            if m.group(1):
                zone = m.group(1).decode()
            else:
                v = [float(n) for n in number.findall(m.group(2))]
                yield zone, list(zip(v[0::2], v[1::2]))

        if not chunk:
            return

        rest = data[end:]


def clip(ring):
    """Sutherland-Hodgman at the borders of Europe"""
    for axis, limit, sign in ((0, WEST, 1), (0, EAST, -1), (1, SOUTH, 1), (1, NORTH, -1)):
        if not ring:
            break

        out = []
        p = ring[-1]
        p_in = (p[axis] - limit) * sign >= 0

        for q in ring:
            q_in = (q[axis] - limit) * sign >= 0

            if q_in != p_in:
                t = (limit - p[axis]) / (q[axis] - p[axis])
                out.append((p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1])))
            if q_in:
                out.append(q)

            p, p_in = q, q_in

        ring = out

    return ring


def simplify(ring):
    """Douglas-Peucker, None if the ring is smaller than the tolerance"""
    k = math.cos(math.radians(ring[0][1])) * METER
    pts = [(x * k, y * METER) for x, y in ring]
    idx = [0]

    for i in range(1, len(pts)):
        if math.dist(pts[i], pts[idx[-1]]) > TOLERANCE / 3:
            idx.append(i)

    if len(idx) < 4:
        return None

    last = len(idx) - 1
    far = max(range(len(idx)), key=lambda j: math.dist(pts[idx[j]], pts[0]))
    keep = {0, far, last}
    stack = [(0, far), (far, last)]

    while stack:
        a, b = stack.pop()
        ax, ay = pts[idx[a]]
        dx, dy = pts[idx[b]][0] - ax, pts[idx[b]][1] - ay
        length = dx * dx + dy * dy or 1e-9
        worst, at = 0.0, -1

        for j in range(a + 1, b):
            px, py = pts[idx[j]][0] - ax, pts[idx[j]][1] - ay
            t = max(0.0, min(1.0, (px * dx + py * dy) / length))
            e = math.hypot(px - t * dx, py - t * dy)
            if e > worst:
                worst, at = e, j

        if worst > TOLERANCE:
            keep.add(at)
            stack += [(a, at), (at, b)]

    return [ring[idx[j]] for j in sorted(keep)] if len(keep) >= 3 else None


def build(archive, release, output):
    names = []
    result = []

    with zipfile.ZipFile(archive) as z:
        name = next(n for n in z.namelist() if n.endswith(".json") or n.endswith(".geojson"))

        with z.open(name) as stream:
            for zone, ring in rings(stream):
                xs = [p[0] for p in ring]
                ys = [p[1] for p in ring]

                if max(xs) < WEST or min(xs) > EAST or max(ys) < SOUTH or min(ys) > NORTH:
                    continue

                ring = clip(ring[:-1] if ring[0] == ring[-1] else ring)
                ring = simplify(ring) if len(ring) >= 3 else None

                if not ring:
                    continue
                if zone not in names:
                    names.append(zone)

                result.append((names.index(zone), ring))

    if not {"Europe/Paris", "Europe/London", "Europe/Athens"} <= set(names) or len(result) < 100:
        raise RuntimeError("unexpected content of the source")

    def fix(v):
        return round(v * 100000)

    data = [b"HCTZ0001", struct.pack("<16s", release.encode()[:15]),
            struct.pack("<4iI", fix(WEST), fix(SOUTH), fix(EAST), fix(NORTH), len(names))]
    data += [struct.pack("<40s", n.encode()[:39]) for n in names]
    data.append(struct.pack("<I", len(result)))

    for index, ring in result:
        data.append(struct.pack("<II", index, len(ring)))
        data.append(struct.pack(f"<{len(ring) * 2}i", *(fix(v) for p in ring for v in p)))

    # complete or not at all

    os.makedirs(os.path.dirname(os.path.abspath(output)), exist_ok=True)

    with open(output + ".tmp", "wb") as f:
        f.write(b"".join(data))

    os.chmod(output + ".tmp", 0o644)
    os.replace(output + ".tmp", output)


def main():
    if len(sys.argv) not in (2, 4):
        sys.exit("Usage: homectld-update-timezones.py <output file> [<timezones-now.geojson.zip> <release>]")

    try:
        if len(sys.argv) == 4:
            release = sys.argv[3]
            build(sys.argv[2], release, sys.argv[1])
        else:
            with tempfile.NamedTemporaryFile(suffix=".zip", dir="/var/tmp") as archive:
                release = download(archive)
                build(archive.name, release, sys.argv[1])
    except Exception as e:
        print(f"Error: {e}")
        sys.exit(1)

    print(f"ok {release}")


main()
