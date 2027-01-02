#!/usr/bin/env python3
"""The areas that want a close view (src/3ds_close_view.c): every map of the
table exists and is an interior that joins no other map on foot (the camera
would jump on the way in), the floors the player goes back and forth between
are all in or all out, and the query answers for those maps and no other, as
the player's location changes."""

import argparse
import json
import pathlib
import re
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
PORT = HERE.parent

GLOBAL_H = """
#include <stddef.h>
#include <stdint.h>
typedef uint16_t u16;
#define ARRAY_COUNT(a) (sizeof(a) / sizeof((a)[0]))
struct SaveBlock1 { struct { int8_t mapGroup, mapNum; } location; };
extern struct SaveBlock1 *gSaveBlock1Ptr;
"""

MAIN_C = """
#include <stdio.h>
#include "global.h"
#include "3ds_close_view.h"
struct SaveBlock1 *gSaveBlock1Ptr;
int main(void)
{
    static struct SaveBlock1 save;

    if (CtrCloseView_Wanted())
        return 1;
    gSaveBlock1Ptr = &save;
    for (int group = 0; group < 64; ++group)
        for (int num = 0; num < 128; ++num)
        {
            bool map = CtrCloseView_Map(group, num);

            save.location.mapGroup = (int8_t)group;
            save.location.mapNum = (int8_t)num;
            /* Asked twice: the answer is kept between changes of map. */
            if (CtrCloseView_Wanted() != map || CtrCloseView_Wanted() != map)
                return 2;
            if (map)
                printf("%d %d\\n", group, num);
        }
    return 0;
}
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default="cc")
    parser.add_argument("--tree", type=pathlib.Path, default=PORT.parent)
    args = parser.parse_args()

    source = (PORT / "src/3ds_close_view.c").read_text(encoding="utf-8")
    table = re.search(r"sCloseMaps\[\] =\n\{(.*?)\n\};", source, re.S).group(1)
    names = re.findall(r"\bMAP_\w+", re.sub(r"/\*.*?\*/", "", table, flags=re.S))
    assert names and len(names) == len(set(names)), "a map twice in the table"

    maps = {}
    groups = json.loads((args.tree / "data/maps/map_groups.json").read_text(encoding="utf-8"))
    for group, key in enumerate(groups["group_order"]):
        for num, folder in enumerate(groups[key]):
            data = json.loads((args.tree / "data/maps" / folder / "map.json").read_text(encoding="utf-8"))
            maps[data["id"]] = (group, num, data)
    for name in names:
        assert name in maps, f"{name} is no map"
        data = maps[name][2]
        assert data["map_type"] in ("MAP_TYPE_INDOOR", "MAP_TYPE_UNDERGROUND"), f"{name} is not an interior"
        assert not data["connections"], f"{name} joins another map on foot"
    # Floors of one place ("..._1F", "..._B1F") that a warp joins.
    place = lambda name: re.sub(r"_B?\d+F$", "", name)
    for name in names:
        for warp in maps[name][2]["warp_events"]:
            other = warp["dest_map"]
            assert place(other) != place(name) or other in names, f"{name} is in the table, {other} is not"

    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        (folder / "global.h").write_text(GLOBAL_H, encoding="utf-8")
        (folder / "main.c").write_text(MAIN_C, encoding="utf-8")
        program = folder / "close_view_test.exe"
        subprocess.run([args.cc, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-iquote", str(folder),
                        f"-I{PORT / 'include'}", "-iquote", str(args.tree / "include"), str(folder / "main.c"),
                        str(PORT / "src/3ds_close_view.c"), "-o", str(program)], check=True)
        run = subprocess.run([str(program)], check=True, capture_output=True, text=True)
    found = {tuple(map(int, line.split())) for line in run.stdout.splitlines()}
    assert found == {maps[name][:2] for name in names}, "the query does not answer for the table's maps"
    print(f"close view: {len(names)} maps, all checks passed")


if __name__ == "__main__":
    main()
