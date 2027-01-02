"""A building model as a Wavefront OBJ with its material and its texture, to
look at it (or measure it) in Blender or any other 3D program:

    python gen_voxel_buildings.py --units --only poke_mart --obj build/obj

Units are the generator's: pixels, +X east, +Y up, +Z south. The shade a face
is drawn with is its material's name. The texture holds the game's own art: it
is for your disk, never for the repository.
"""
import os

import voxel_building as vb

SHADES = {vb.SHADE_ART: "art", vb.SHADE_EAST: "east", vb.SHADE_WEST: "west", vb.SHADE_BACK: "back"}


def export(model, out_dir):
    """Writes NAME.obj, NAME.mtl and NAME.png; returns the .obj's path."""
    os.makedirs(out_dir, exist_ok=True)
    base = os.path.join(out_dir, model.name)
    w, h = model.art.size
    model.art.save(base + ".png")
    with open(base + ".mtl", "w", encoding="utf-8", newline="\n") as f:
        for shade in SHADES.values():
            f.write("newmtl %s\nKa 1 1 1\nKd 1 1 1\nmap_Kd %s.png\nmap_d %s.png\n\n"
                    % (shade, model.name, model.name))
    points, texels, faces = {}, {}, {}
    for tri, shade, _tag in model.mesh.tris:
        corners = [(points.setdefault(tuple(p[:3]), len(points) + 1),
                    texels.setdefault(tuple(p[3:]), len(texels) + 1)) for p in tri]
        faces.setdefault(SHADES.get(shade, "art"), []).append(corners)
    with open(base + ".obj", "w", encoding="utf-8", newline="\n") as f:
        f.write("mtllib %s.mtl\no %s\n" % (model.name, model.name))
        f.writelines("v %.6g %.6g %.6g\n" % p for p in points)
        f.writelines("vt %.8g %.8g\n" % (u / w, 1.0 - v / h) for u, v in texels)
        for shade, tris in faces.items():
            f.write("usemtl %s\n" % shade)
            f.writelines("f %s\n" % " ".join("%d/%d" % c for c in corners) for corners in tris)
    return base + ".obj"
