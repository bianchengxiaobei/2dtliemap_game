# -*- coding: utf-8 -*-
"""M38-T2 垂直验收地图生成器。

生成 assets/maps/vertical_demo_m38：
  - 10x8 chunks（100x80 格）；
  - 一栋 z=0/z=1 两层住宅（墙、门、窗、木地板、房间）；
  - 一条 z=0→1、单格水平、双向楼梯；
  - 二楼东侧开放楼板边缘/小阳台，以及二楼另一扇窗；
  - z=-1 地下室（房间、地板、墙、楼梯、无窗、箱子/工作台）；
  - 每层至少一台工作台，供同层制作交互验收；
  - map.json 的 verticalLinks 与固定 seed/stats/mapHash。


用法:
  py -3 tools/gen_vertical_demo.py
  py -3 tools/gen_vertical_demo.py --clean --stats build/vertical_demo_m38_stats.json
"""

import argparse
import json
import math
import os
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CHUNK = 10
DEFAULT_NAME = "vertical_demo_m38"
DEFAULT_SEED = 20261201
GEN_VERSION = 3
FORMAT = "zomboidlike-map-v1"
DEFAULT_FLOOR = "tile.floor.grass"
LEGEND = {"g": "tile.floor.grass", "d": "tile.floor.dirt", "w": "tile.floor.wood"}
SOLID_SPRITES = {"wall.brick", "wall.window_h", "wall.window_v", "wall.door",
                 "object.tree", "object.workbench", "object.campfire", "object.barricade"}

HOUSE_X = 68
HOUSE_Y = 18
HOUSE_W = 8
HOUSE_H = 10
STAIRS_FROM = (70, 20, 0)
STAIRS_TO = (70, 19, 1)
STAIRS_ID = "m38_house_stairs"
BASEMENT_STAIRS_FROM = (69, 20, -1)
BASEMENT_STAIRS_TO = (69, 19, 0)
BASEMENT_STAIRS_ID = "m38_house_basement_stairs"
UPPER_BALCONY = ((75, 21), (76, 20), (76, 21), (76, 22))
UPPER_EAST_WINDOW = (75, 24)
GROUND_WORKBENCH = (73, 25, 0)
UPPER_WORKBENCH = (73, 25, 1)


def _inside(x, y, w, h):
    return 0 <= x < w and 0 <= y < h


class MapData:
    def __init__(self, chunks_x, chunks_y):
        self.chunks_x = int(chunks_x)
        self.chunks_y = int(chunks_y)
        self.w = self.chunks_x * CHUNK
        self.h = self.chunks_y * CHUNK
        self.floor = {}
        self.objects = []
        self.rooms = []
        self.next_room_id = 1

    def in_bounds(self, x, y):
        return _inside(x, y, self.w, self.h)

    def set_floor(self, x, y, char):
        if self.in_bounds(x, y) and char != "g":
            self.floor[(x, y)] = char

    def add_object(self, x, y, z, layer, sprite, solid=None):
        if solid is None:
            solid = sprite in SOLID_SPRITES
        self.objects.append({
            "x": int(x), "y": int(y), "z": int(z),
            "layer": layer, "sprite": sprite, "solid": bool(solid),
        })

    def add_room(self, x, y, w, h, name, z=0):
        room_id = self.next_room_id
        self.next_room_id += 1
        self.rooms.append({
            "x": int(x), "y": int(y), "w": int(w), "h": int(h),
            "id": room_id, "name": name, "z": int(z),
        })
        return room_id


def build_house(mapd):
    x0, y0, w, h = HOUSE_X, HOUSE_Y, HOUSE_W, HOUSE_H
    door_x = x0 + 3
    north_window_x = x0 + 3
    west_window_y = y0 + 5
    east_window_y = y0 + 6
    balcony_opening_y = y0 + 3

    for z in (0, 1):
        for ly in range(h):
            for lx in range(w):
                x, y = x0 + lx, y0 + ly
                perimeter = lx == 0 or ly == 0 or lx == w - 1 or ly == h - 1
                if perimeter:
                    if z == 0 and ly == h - 1 and x == door_x:
                        sprite = "wall.door"
                    elif z == 0 and ly == 0 and x == north_window_x:
                        sprite = "wall.window_h"
                    elif z == 1 and lx == 0 and y == west_window_y:
                        sprite = "wall.window_v"
                    elif z == 1 and lx == w - 1 and y == east_window_y:
                        sprite = "wall.window_v"
                    elif z == 1 and lx == w - 1 and y == balcony_opening_y:
                        continue
                    else:
                        sprite = "wall.brick"
                    mapd.add_object(x, y, z, "wall", sprite)
                else:
                    if z == 0:
                        mapd.set_floor(x, y, "w")
                    else:
                        mapd.add_object(x, y, z, "floor", "tile.floor.wood")
        mapd.add_room(x0 + 1, y0 + 1, w - 2, h - 2,
                      "m38_house_ground" if z == 0 else "m38_house_upper", z=z)

    # 二楼东侧开放楼板/小阳台：门槛格与三格平台，外缘没有墙，用于验收
    # “走到楼板边缘停步”；平台不覆盖一楼，保持上下层独立碰撞。
    for bx, by in UPPER_BALCONY:
        mapd.add_object(bx, by, 1, "floor", "tile.floor.wood")

    # 每层一台工作台；工作台是静态家具/制作站，按 z 同层交互。
    for spot in (GROUND_WORKBENCH, UPPER_WORKBENCH):
        mapd.add_object(spot[0], spot[1], spot[2], "furniture", "object.workbench")


    # 地下室与地面同 footprint，但无窗；楼梯在室内另一侧。
    for ly in range(h):
        for lx in range(w):
            x, y = x0 + lx, y0 + ly
            perimeter = lx == 0 or ly == 0 or lx == w - 1 or ly == h - 1
            if perimeter:
                mapd.add_object(x, y, -1, "wall", "wall.brick")
            else:
                mapd.add_object(x, y, -1, "floor", "tile.floor.wood")
    mapd.add_room(x0 + 1, y0 + 1, w - 2, h - 2,
                  "m38_house_basement", z=-1)
    mapd.add_object(73, 24, -1, "furniture", "object.crate")
    mapd.add_object(72, 24, -1, "furniture", "object.workbench")

    # 楼梯本体不阻挡；上端格另有 z=1 木地板。
    mapd.add_object(STAIRS_FROM[0], STAIRS_FROM[1], STAIRS_FROM[2],
                    "furniture", "object.stairs_bottom_n")
    mapd.add_object(STAIRS_TO[0], STAIRS_TO[1], STAIRS_TO[2],
                    "furniture", "object.stairs_top_n")
    mapd.add_object(BASEMENT_STAIRS_FROM[0], BASEMENT_STAIRS_FROM[1],
                    BASEMENT_STAIRS_FROM[2], "furniture",
                    "object.stairs_bottom_n")
    mapd.add_object(BASEMENT_STAIRS_TO[0], BASEMENT_STAIRS_TO[1],
                    BASEMENT_STAIRS_TO[2], "furniture",
                    "object.stairs_top_n")


def build_links():
    return [{
        "id": STAIRS_ID,
        "kind": "stairs",
        "facing": "north",
        "from": {"x": STAIRS_FROM[0], "y": STAIRS_FROM[1], "z": STAIRS_FROM[2]},
        "to": {"x": STAIRS_TO[0], "y": STAIRS_TO[1], "z": STAIRS_TO[2]},
        "triggerRadius": 0.35,
        "cost": 1.6,
        "durationSeconds": 0.7,
    }, {
        "id": BASEMENT_STAIRS_ID,
        "kind": "stairs",
        "facing": "north",
        "from": {"x": BASEMENT_STAIRS_FROM[0], "y": BASEMENT_STAIRS_FROM[1],
                 "z": BASEMENT_STAIRS_FROM[2]},
        "to": {"x": BASEMENT_STAIRS_TO[0], "y": BASEMENT_STAIRS_TO[1],
               "z": BASEMENT_STAIRS_TO[2]},
        "triggerRadius": 0.35,
        "cost": 1.6,
        "durationSeconds": 0.7,
    }]


def floor_at(mapd, x, y, z):
    if z == 0:
        return True  # floors 网格始终有默认地面/覆盖地面
    return any(obj["x"] == x and obj["y"] == y and obj["z"] == z and
               obj["layer"] == "floor" for obj in mapd.objects)


def endpoint_standable(mapd, x, y, z):
    if not mapd.in_bounds(x, y) or not floor_at(mapd, x, y, z):
        return False
    for obj in mapd.objects:
        if obj["x"] == x and obj["y"] == y and obj["z"] == z and obj.get("solid"):
            return False
    return True


def _valid_id(value):
    if not isinstance(value, str) or not (1 <= len(value) <= 64):
        return False
    return all(char.isascii() and (char.isalnum() or char in "_.-")
               for char in value)


def validate_links(links, bounds, standable):
    """返回错误列表；合法返回空列表。与 C++ 的几何规则保持同一契约。"""
    errors = []
    ids = set()
    pairs = set()
    facing_cells = set()
    if not isinstance(links, list):
        return ["not_array"]

    for index, link in enumerate(links):
        prefix = "links[%d]" % index
        reason = None
        if not isinstance(link, dict):
            errors.append(prefix + ":not_object")
            continue
        link_id = link.get("id")
        if not _valid_id(link_id):
            reason = "id"
        elif link_id in ids:
            reason = "duplicate_id"
        if reason is None and link.get("kind") != "stairs":
            reason = "kind"
        facing = link.get("facing")
        if reason is None and facing not in ("north", "west"):
            reason = "facing"
        start = link.get("from")
        end = link.get("to")
        if reason is None:
            if not isinstance(start, dict) or not isinstance(end, dict):
                reason = "endpoint"
            else:
                try:
                    sx, sy, sz = int(start["x"]), int(start["y"]), int(start["z"])
                    ex, ey, ez = int(end["x"]), int(end["y"]), int(end["z"])
                except (KeyError, TypeError, ValueError):
                    reason = "endpoint"
                else:
                    if sz < -1 or sz >= 8 or ez < -1 or ez >= 8:
                        reason = "z_range"
                    elif not (bounds[0] <= sx < bounds[2] and
                              bounds[1] <= sy < bounds[3]) or \
                            not (bounds[0] <= ex < bounds[2] and
                                 bounds[1] <= ey < bounds[3]):
                        reason = "bounds"
                    elif abs(sx - ex) + abs(sy - ey) != 1:
                        reason = "adjacency"
                    elif abs(ez - sz) != 1:
                        reason = "floor_delta"
        if reason is None:
            for key, default, low, high in (
                    ("triggerRadius", 0.35, 0.15, 0.45),
                    ("cost", 1.6, 1.0, 4.0),
                    ("durationSeconds", 0.7, 0.25, 2.0)):
                value = link.get(key, default)
                if not isinstance(value, (int, float)) or isinstance(value, bool) or \
                        not math.isfinite(value) or not low <= value <= high:
                    reason = key
                    break
        if reason is None:
            start_key = (sx, sy, sz)
            end_key = (ex, ey, ez)
            pair = tuple(sorted((start_key, end_key)))
            if pair in pairs:
                reason = "duplicate_endpoints"
            elif (start_key, facing) in facing_cells or (end_key, facing) in facing_cells:
                reason = "duplicate_facing"
        if reason is None:
            if not standable(sx, sy, sz) or not standable(ex, ey, ez):
                reason = "endpoint_not_standable"
        if reason is not None:
            errors.append("%s:%s" % (prefix, reason))
            continue
        ids.add(link_id)
        pairs.add(tuple(sorted(((sx, sy, sz), (ex, ey, ez)))))
        facing_cells.add(((sx, sy, sz), facing))
        facing_cells.add(((ex, ey, ez), facing))
    return errors


def write_map(mapd, out_dir, meta):
    out_dir = Path(out_dir)
    chunks_dir = out_dir / "chunks"
    chunks_dir.mkdir(parents=True, exist_ok=True)
    objects_by_chunk = {}
    for obj in mapd.objects:
        objects_by_chunk.setdefault((obj["x"] // CHUNK, obj["y"] // CHUNK), []).append(obj)

    written = 0
    for cy in range(mapd.chunks_y):
        for cx in range(mapd.chunks_x):
            x0, y0 = cx * CHUNK, cy * CHUNK
            floors = []
            for ly in range(CHUNK):
                row = []
                for lx in range(CHUNK):
                    row.append("g" if (x0 + lx, y0 + ly) not in mapd.floor
                               else mapd.floor[(x0 + lx, y0 + ly)])
                floors.append("".join(row))
            objs = sorted(objects_by_chunk.get((cx, cy), []),
                          key=lambda item: (item["y"], item["x"], item["z"], item["sprite"]))
            rooms = []
            for room in sorted(mapd.rooms, key=lambda item: item["id"]):
                rx0, ry0 = room["x"], room["y"]
                rx1, ry1 = rx0 + room["w"], ry0 + room["h"]
                ix0, iy0 = max(rx0, x0), max(ry0, y0)
                ix1, iy1 = min(rx1, x0 + CHUNK), min(ry1, y0 + CHUNK)
                if ix0 < ix1 and iy0 < iy1:
                    entry = {
                        "x": ix0 - x0, "y": iy0 - y0,
                        "w": ix1 - ix0, "h": iy1 - iy0,
                        "id": room["id"], "name": room["name"],
                    }
                    if room["z"]:
                        entry["z"] = room["z"]
                    rooms.append(entry)
            if not objs and not rooms and all(row == "gggggggggg" for row in floors):
                continue

            payload = {"cx": cx, "cy": cy, "floors": floors}
            if objs:
                payload["objects"] = []
                for obj in objs:
                    entry = {key: value for key, value in obj.items()
                             if key != "solid" or value}
                    entry["x"] = obj["x"] - x0
                    entry["y"] = obj["y"] - y0
                    payload["objects"].append(entry)
            if rooms:
                payload["rooms"] = rooms
            cell = chunks_dir / ("c%d_%d" % (cx // 30, cy // 30))
            cell.mkdir(parents=True, exist_ok=True)
            path = cell / ("chunk_%d_%d.json" % (cx, cy))
            with path.open("w", encoding="utf-8", newline="\n") as handle:
                json.dump(payload, handle, ensure_ascii=False, indent=1)
                handle.write("\n")
            written += 1

    with (out_dir / "map.json").open("w", encoding="utf-8", newline="\n") as handle:
        json.dump(meta, handle, ensure_ascii=False, indent=1)
        handle.write("\n")
    return written


def compute_map_hash(out_dir):
    hash_value = 14695981039346656037
    prime = 1099511628211
    mask = (1 << 64) - 1
    out_dir = Path(out_dir)
    for path in sorted((item for item in out_dir.rglob("*") if item.is_file()),
                       key=lambda item: item.relative_to(out_dir).as_posix()):
        relative = path.relative_to(out_dir).as_posix().encode("utf-8")
        data = path.read_bytes()
        for byte in len(relative).to_bytes(4, "little"):
            hash_value = ((hash_value ^ byte) * prime) & mask
        for byte in relative:
            hash_value = ((hash_value ^ byte) * prime) & mask
        for byte in len(data).to_bytes(8, "little"):
            hash_value = ((hash_value ^ byte) * prime) & mask
        for byte in data:
            hash_value = ((hash_value ^ byte) * prime) & mask
    return "%016x" % hash_value


def write_json(path, payload):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="\n") as handle:
        json.dump(payload, handle, ensure_ascii=False, indent=1)
        handle.write("\n")


def generate(out_dir, name=DEFAULT_NAME, seed=DEFAULT_SEED, chunks_x=10, chunks_y=8,
             clean=False, stats_path=None):
    out_dir = Path(out_dir)
    if clean and out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    mapd = MapData(chunks_x, chunks_y)
    build_house(mapd)
    links = build_links()
    bounds = (0, 0, mapd.w, mapd.h)
    errors = validate_links(links, bounds,
                            lambda x, y, z: endpoint_standable(mapd, x, y, z))
    if errors:
        raise SystemExit("verticalLinks 校验失败: " + ", ".join(errors))

    meta = {
        "format": FORMAT,
        "name": name,
        "generator": {
            "tool": "tools/gen_vertical_demo.py",
            "version": GEN_VERSION,
            "seed": seed,
            "params": {
                "chunks": "%dx%d" % (chunks_x, chunks_y),
                "house": [HOUSE_X, HOUSE_Y, HOUSE_W, HOUSE_H],
                "stairs": STAIRS_ID,
                "basementStairs": BASEMENT_STAIRS_ID,
            },
        },
        "bounds": {"chunkX0": 0, "chunkY0": 0,
                   "chunksX": chunks_x, "chunksY": chunks_y},
        "terrain": {"defaultFloor": DEFAULT_FLOOR},
        "legend": dict(LEGEND),
        "verticalLinks": links,
    }

    written = write_map(mapd, out_dir, meta)
    map_hash = compute_map_hash(out_dir)
    object_counts = {}
    floor_counts = {}
    for obj in mapd.objects:
        object_counts[obj["sprite"]] = object_counts.get(obj["sprite"], 0) + 1
    for char in mapd.floor.values():
        floor_counts[char] = floor_counts.get(char, 0) + 1

    stats = {
        "mapId": name,
        "seed": seed,
        "generatorVersion": GEN_VERSION,
        "bounds": meta["bounds"],
        "chunksTotal": chunks_x * chunks_y,
        "chunksWritten": written,
        "sparseChunks": chunks_x * chunks_y - written,
        "objects": len(mapd.objects),
        "objectKinds": object_counts,
        "rooms": len(mapd.rooms),
        "floorOverrides": len(mapd.floor),
        "floorKinds": floor_counts,
        "verticalLinks": len(links),
        "stairs": [STAIRS_ID, BASEMENT_STAIRS_ID],
        "mapHash": map_hash,
    }
    if stats_path:
        write_json(stats_path, stats)
    return stats


def parse_chunks(value):
    try:
        parts = str(value).lower().split("x")
        chunks_x, chunks_y = int(parts[0]), int(parts[1])
    except (ValueError, IndexError):
        raise argparse.ArgumentTypeError("--chunks 必须形如 10x8")
    if chunks_x <= 0 or chunks_y <= 0:
        raise argparse.ArgumentTypeError("--chunks 尺寸必须为正")
    return chunks_x, chunks_y


def main():
    parser = argparse.ArgumentParser(description="M38 垂直验收地图生成器")
    parser.add_argument("--name", default=DEFAULT_NAME)
    parser.add_argument("--seed", type=int, default=DEFAULT_SEED)
    parser.add_argument("--chunks", type=parse_chunks, default=(10, 8))
    parser.add_argument("--out", default="")
    parser.add_argument("--stats", default="")
    parser.add_argument("--clean", action="store_true")
    args = parser.parse_args()

    out_dir = Path(args.out) if args.out else ROOT / "assets" / "maps" / args.name
    stats_path = Path(args.stats) if args.stats else \
        ROOT / "assets" / "maps" / (args.name + "_stats.json")
    stats = generate(out_dir, name=args.name, seed=args.seed,
                     chunks_x=args.chunks[0], chunks_y=args.chunks[1],
                     clean=args.clean, stats_path=stats_path)
    print("map    : %s" % out_dir)
    print("size   : %dx%d chunks" % (args.chunks[0], args.chunks[1]))
    print("content: %d links | %d rooms | %d objects | %d floor overrides" % (
        stats["verticalLinks"], stats["rooms"], stats["objects"],
        stats["floorOverrides"]))
    print("chunks : %d/%d written (sparse %d)" % (
        stats["chunksWritten"], stats["chunksTotal"], stats["sparseChunks"]))
    print("mapHash: %s" % stats["mapHash"])
    print("stats  : %s" % stats_path)


if __name__ == "__main__":
    main()

