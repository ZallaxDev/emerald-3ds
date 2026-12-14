"""Export a map's hand-made mesh from Blender for scripts/gen_voxel_meshes.py.

Run inside Blender (its Python), on the .blend in assets/voxel/meshes/:

    blender --background assets/voxel/meshes/meteor_falls_1f_1r.blend \
        --python scripts/blender_mesh_export.py

or from the Blender MCP with exec(open(<this file>).read()). The object named
by the blend's custom property "voxel_layout" on the scene (else the first
mesh whose name does not start with "preview") is written, triangulated, with
its materials and UVs and Blender's own axes, to assets/voxel/meshes/
<LAYOUT_ID>.obj beside the .blend.
"""
import os

import bpy


def export(layout=None, obj_name=None):
    scene = bpy.context.scene
    layout = layout or scene.get("voxel_layout")
    if not layout:
        raise RuntimeError("the scene has no voxel_layout property")
    meshes = [o for o in scene.objects if o.type == "MESH" and not o.name.startswith("preview")]
    ob = bpy.data.objects[obj_name] if obj_name else (scene.get("voxel_object") and bpy.data.objects[scene["voxel_object"]]) or meshes[0]
    out = os.path.join(os.path.dirname(bpy.data.filepath), layout + ".obj")
    if bpy.context.object is not None and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    for o in scene.objects:
        o.select_set(False)
    # The model is edited leant, as the console shows it (scene property
    # voxel_lean: a point h up stands lean * h further north). The file holds
    # it upright; the console leans it again by its own setting.
    lean = float(scene.get("voxel_lean", 0.0))
    tmp = ob.copy()
    tmp.data = ob.data.copy()
    tmp.name = "voxel_export_tmp"
    scene.collection.objects.link(tmp)
    for v in tmp.data.vertices:
        v.co.y -= lean * v.co.z
    tmp.select_set(True)
    bpy.context.view_layer.objects.active = tmp
    try:
        bpy.ops.wm.obj_export(filepath=out, export_selected_objects=True, apply_modifiers=True,
                              export_triangulated_mesh=True, export_materials=True, export_uv=True,
                              export_normals=False, forward_axis="Y", up_axis="Z",
                              global_scale=1.0, path_mode="STRIP")
    finally:
        mesh = tmp.data
        bpy.data.objects.remove(tmp, do_unlink=True)
        bpy.data.meshes.remove(mesh)
    bpy.context.view_layer.objects.active = ob
    mtl = os.path.splitext(out)[0] + ".mtl"
    if os.path.exists(mtl):
        os.remove(mtl)      # materials are read by name only
    return {"obj": out, "object": ob.name, "faces": len(ob.data.polygons)}


if __name__ == "__main__":
    print(export())
