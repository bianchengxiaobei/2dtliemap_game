# -*- coding: utf-8 -*-
"""M38-T2 verticalLinks 契约与 vertical_demo_m38 数据测试。"""

import copy
import json
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import gen_vertical_demo

MAP_DIR = ROOT / "assets" / "maps" / "vertical_demo_m38"
STATS_PATH = ROOT / "assets" / "maps" / "vertical_demo_m38_stats.json"
CHUNK = 10
EXPECTED_MAP_HASH = "9cd09fb0d7413feb"


class VerticalDemoDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.meta = json.loads((MAP_DIR / "map.json").read_text(encoding="utf-8"))
        cls.stats = json.loads(STATS_PATH.read_text(encoding="utf-8"))
        cls.chunks = []
        cls.objects = []
        cls.rooms = []
        cls.ground_floors = {}
        cls.floor_objects = set()
        for path in sorted((MAP_DIR / "chunks").glob("*/chunk_*.json")):
            data = json.loads(path.read_text(encoding="utf-8"))
            cls.chunks.append(data)
            x0 = int(data["cx"]) * CHUNK
            y0 = int(data["cy"]) * CHUNK
            for ly, row in enumerate(data.get("floors", [])):
                for lx, char in enumerate(row):
                    cls.ground_floors[(x0 + lx, y0 + ly)] = char
            for obj in data.get("objects", []):
                item = (x0 + int(obj["x"]), y0 + int(obj["y"]),
                        int(obj.get("z", 0)), obj["layer"], obj["sprite"],
                        bool(obj.get("solid", False)))
                cls.objects.append(item)
                if item[3] == "floor":
                    cls.floor_objects.add((item[0], item[1], item[2]))
            for room in data.get("rooms", []):
                cls.rooms.append((x0 + int(room["x"]), y0 + int(room["y"]),
                                  int(room.get("z", 0)), room["name"],
                                  int(room["w"]), int(room["h"])))
        bounds = cls.meta["bounds"]
        cls.bounds = (bounds["chunkX0"] * CHUNK, bounds["chunkY0"] * CHUNK,
                      (bounds["chunkX0"] + bounds["chunksX"]) * CHUNK,
                      (bounds["chunkY0"] + bounds["chunksY"]) * CHUNK)

    def _standable(self, x, y, z):
        if not (self.bounds[0] <= x < self.bounds[2] and
                self.bounds[1] <= y < self.bounds[3]):
            return False
        if z == 0:
            return True
        return (x, y, z) in self.floor_objects

    def test_map_metadata_stats_and_hash(self):
        self.assertEqual(self.meta["format"], "zomboidlike-map-v1")
        self.assertEqual(self.meta["name"], "vertical_demo_m38")
        self.assertEqual(self.meta["generator"]["seed"], 20261201)
        self.assertEqual(self.meta["generator"]["version"], 3)
        self.assertEqual(self.meta["bounds"],
                         {"chunkX0": 0, "chunkY0": 0, "chunksX": 10, "chunksY": 8})
        self.assertEqual(self.stats["mapId"], self.meta["name"])
        self.assertEqual(self.stats["seed"], 20261201)
        self.assertEqual(self.stats["verticalLinks"], 2)
        self.assertEqual(self.stats["chunksTotal"], 80)
        self.assertEqual(self.stats["chunksWritten"], 4)
        self.assertEqual(self.stats["rooms"], 3)
        self.assertEqual(self.stats["objects"], 203)
        self.assertEqual(self.stats["mapHash"], EXPECTED_MAP_HASH)
        self.assertEqual(gen_vertical_demo.compute_map_hash(MAP_DIR),
                         EXPECTED_MAP_HASH)

    def test_vertical_link_is_cross_chunk_and_valid(self):
        links = self.meta["verticalLinks"]
        self.assertEqual(len(links), 2)
        link = links[0]
        self.assertEqual(link["id"], "m38_house_stairs")
        self.assertEqual(link["kind"], "stairs")
        self.assertEqual(link["facing"], "north")
        self.assertEqual(link["from"], {"x": 70, "y": 20, "z": 0})
        self.assertEqual(link["to"], {"x": 70, "y": 19, "z": 1})
        basement = links[1]
        self.assertEqual(basement["id"], "m38_house_basement_stairs")
        self.assertEqual(basement["from"], {"x": 69, "y": 20, "z": -1})
        self.assertEqual(basement["to"], {"x": 69, "y": 19, "z": 0})
        self.assertEqual(link["from"]["y"] // CHUNK, 2)
        self.assertEqual(link["to"]["y"] // CHUNK, 1)
        self.assertEqual(link["triggerRadius"], 0.35)
        self.assertEqual(link["cost"], 1.6)
        self.assertEqual(link["durationSeconds"], 0.7)
        self.assertEqual(gen_vertical_demo.validate_links(
            links, self.bounds, self._standable), [])

    def test_two_story_house_stairs_and_floors(self):
        room_names = {(room[2], room[3]) for room in self.rooms}
        self.assertIn((0, "m38_house_ground"), room_names)
        self.assertIn((1, "m38_house_upper"), room_names)
        self.assertIn((-1, "m38_house_basement"), room_names)
        for x in range(69, 75):
            for y in range(19, 27):
                self.assertEqual(self.ground_floors[(x, y)], "w")
                self.assertIn((x, y, 1), self.floor_objects)
                self.assertIn((x, y, -1), self.floor_objects)
        sprites = {(obj[2], obj[4]) for obj in self.objects}
        self.assertIn((0, "wall.door"), sprites)
        self.assertIn((0, "wall.window_h"), sprites)
        self.assertIn((1, "wall.window_v"), sprites)
        self.assertIn((0, "object.stairs_bottom_n"), sprites)
        self.assertIn((1, "object.stairs_top_n"), sprites)
        self.assertIn((-1, "object.stairs_bottom_n"), sprites)
        self.assertIn((0, "object.stairs_top_n"), sprites)
        self.assertIn((-1, "object.crate"), sprites)
        self.assertIn((-1, "object.workbench"), sprites)
        self.assertFalse(any(obj[2] == -1 and obj[4].startswith("wall.window")
                             for obj in self.objects))
        stair_objects = [obj for obj in self.objects
                         if obj[4].startswith("object.stairs_")]
        self.assertEqual(len(stair_objects), 4)
        self.assertTrue(all(not obj[5] for obj in stair_objects))
        for obj in self.objects:
            self.assertIn(obj[2], (-1, 0, 1), obj)
        self.assertIn((70, 20, 0, "furniture", "object.stairs_bottom_n", False),
                      self.objects)
        self.assertIn((70, 19, 1, "furniture", "object.stairs_top_n", False),
                      self.objects)
        self.assertIn((69, 20, -1, "furniture", "object.stairs_bottom_n", False),
                      self.objects)
        self.assertIn((69, 19, 0, "furniture", "object.stairs_top_n", False),
                      self.objects)
        for endpoint in ((70, 20, 0), (70, 19, 1), (69, 20, -1), (69, 19, 0)):
            blocked = [obj for obj in self.objects
                       if obj[:3] == endpoint and obj[5]]
            self.assertEqual(blocked, [], endpoint)
            self.assertTrue(self._standable(*endpoint), endpoint)

    def test_t10_final_content_contract(self):
        upper_windows = [obj for obj in self.objects
                         if obj[2] == 1 and obj[4].startswith("wall.window")]
        self.assertGreaterEqual(len(upper_windows), 2)
        self.assertIn((75, 24, 1, "wall", "wall.window_v", True),
                      self.objects)
        for point in ((75, 21), (76, 20), (76, 21), (76, 22)):
            self.assertIn((point[0], point[1], 1, "floor",
                           "tile.floor.wood", False), self.objects)
        self.assertNotIn((77, 22, 1, "floor", "tile.floor.wood", False),
                         self.objects)
        self.assertEqual([obj for obj in self.objects
                          if obj[:3] == (77, 22, 1) and obj[5]], [])
        for spot in ((73, 25, 0), (73, 25, 1)):
            self.assertIn((spot[0], spot[1], spot[2], "furniture",
                           "object.workbench", True), self.objects)
        self.assertIn((72, 24, -1, "furniture", "object.workbench", True),
                      self.objects)
        self.assertEqual(self.stats["objectKinds"]["object.workbench"], 3)
        self.assertEqual([obj for obj in self.objects
                          if obj[2] == -1 and obj[4].startswith("wall.window")],
                         [])

    def test_validator_rejects_bad_links(self):
        base = {
            "id": "cross", "kind": "stairs", "facing": "north",
            "from": {"x": 9, "y": 4, "z": 0},
            "to": {"x": 10, "y": 4, "z": 1},
        }
        standable = lambda x, y, z: True
        self.assertEqual(gen_vertical_demo.validate_links(
            [base], (0, 0, 20, 20), standable), [])

        basement = copy.deepcopy(base)
        basement["id"] = "basement"
        basement["from"]["z"] = -1
        basement["to"]["z"] = 0
        self.assertEqual(gen_vertical_demo.validate_links(
            [basement], (0, 0, 20, 20), standable), [])

        duplicate = copy.deepcopy(base)
        duplicate["to"] = {"x": 9, "y": 3, "z": 1}
        self.assertTrue(any("duplicate_id" in error for error in
                            gen_vertical_demo.validate_links(
                                [base, duplicate], (0, 0, 20, 20), standable)))

        bad_z = copy.deepcopy(base)
        bad_z["to"]["z"] = 2
        self.assertTrue(any("floor_delta" in error for error in
                            gen_vertical_demo.validate_links(
                                [bad_z], (0, 0, 20, 20), standable)))

        bad_bounds = copy.deepcopy(base)
        bad_bounds["from"]["x"] = 20
        bad_bounds["to"]["x"] = 20
        self.assertTrue(any("bounds" in error for error in
                            gen_vertical_demo.validate_links(
                                [bad_bounds], (0, 0, 20, 20), standable)))

        blocked = copy.deepcopy(base)
        self.assertTrue(any("endpoint_not_standable" in error for error in
                            gen_vertical_demo.validate_links(
                                [blocked], (0, 0, 20, 20),
                                lambda x, y, z: False)))

        duplicate_facing = copy.deepcopy(base)
        duplicate_facing["id"] = "other"
        duplicate_facing["from"] = {"x": 8, "y": 4, "z": 0}
        duplicate_facing["to"] = {"x": 9, "y": 4, "z": 1}
        shared = copy.deepcopy(base)
        shared["id"] = "third"
        shared["from"] = {"x": 9, "y": 4, "z": 1}
        shared["to"] = {"x": 9, "y": 3, "z": 2}
        self.assertTrue(any("duplicate_facing" in error for error in
                            gen_vertical_demo.validate_links(
                                [duplicate_facing, shared], (0, 0, 20, 20),
                                standable)))


if __name__ == "__main__":
    unittest.main()



