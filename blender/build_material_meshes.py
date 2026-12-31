import bpy
import bmesh
import json
import math
import sys
from pathlib import Path
from mathutils import Vector

root = Path(r"H:\KR_Flugstudio\KR_Material_Viewer")
mat_root = root / "Materials"
out_blend_dir = root / "assets" / "preview_meshes"
out_png_dir = root / "cache" / "mesh_previews"
out_manifest = root / "data" / "material_index" / "mesh_manifest.json"
out_blend_dir.mkdir(parents=True, exist_ok=True)
out_png_dir.mkdir(parents=True, exist_ok=True)
out_manifest.parent.mkdir(parents=True, exist_ok=True)

# Reuse exact PBR builder from KR Material Bridge
sys.path.insert(0, str(root / "blender" / "kr_material_bridge"))
import __init__ as bridge

db = json.loads((root / "data" / "material_index" / "materials_db.json").read_text(encoding="utf-8"))
by_id = {m["id"].lower(): m for m in db.get("materials", [])}

# Limit optional arg for quick testing; default = all 47 FBX + 7 alpha/atlas = 54
only_ids = set(a.lower() for a in sys.argv[sys.argv.index("--") + 1:]) if "--" in sys.argv else set()

def pick_best_fbx(folder: Path):
    fbxs = sorted(folder.glob("*.fbx"))
    if not fbxs:
        return None
    # Prefer VarA_LOD0 or VarB_LOD0 for foliage packs (not too huge), else exact <id>.fbx
    for pref in ("VarA_LOD0", "VarA_LOD1", f"{folder.name}.fbx"):
        for f in fbxs:
            if pref.lower() in f.name.lower():
                return f
    return fbxs[0]

def setup_studio(objs):
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x = 512
    sc.render.resolution_y = 320
    sc.render.resolution_percentage = 100
    sc.view_settings.view_transform = "AgX"
    sc.view_settings.exposure = 0.0

    world = bpy.data.worlds.new("StudioWorld")
    sc.world = world
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs[0].default_value = (0.018, 0.022, 0.030, 1.0)
        bg.inputs[1].default_value = 0.65

    # Compute combined world bbox
    pts = []
    for o in objs:
        if o.type == "MESH":
            pts.extend(o.matrix_world @ Vector(c) for c in o.bound_box)
    if not pts:
        return
    mn = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    mx = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    center = (mn + mx) * 0.5
    size = max((mx - mn).length, 0.2)

    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = 50.0
    cam = bpy.data.objects.new("PreviewCam", cam_data)
    sc.collection.objects.link(cam)
    sc.camera = cam
    cam_dir = Vector((0.85, -1.0, 0.45)).normalized()
    cam.location = center + cam_dir * (size * 1.25)
    cam.rotation_euler = (center - cam.location).to_track_quat("-Z", "Y").to_euler()

    bpy.ops.object.light_add(type="SUN", location=cam.location)
    sun = bpy.context.active_object
    sun.data.energy = 5.0
    sun.data.color = (1.0, 0.96, 0.90)
    sun.rotation_euler = (center - cam.location).to_track_quat("-Z", "Y").to_euler()

def make_curved_card(name, kind):
    bm = bmesh.new()
    uv = bm.loops.layers.uv.verify()
    nx, ny = 8, 12
    verts = []
    for j in range(ny + 1):
        row = []
        v = j / ny
        for i in range(nx + 1):
            u = i / nx
            x = (u - 0.5) * (0.9 if kind == "decal" else 0.75)
            if kind == "decal":
                y = (v - 0.5) * 1.6
                z = 0.02 * math.sin(u * math.pi)
            else:
                y = 0.10 * math.sin(v * math.pi) - 0.06 * (u - 0.5) ** 2
                z = v * 1.35
            row.append(bm.verts.new(Vector((x, y, z))))
        verts.append(row)
    for j in range(ny):
        for i in range(nx):
            f = bm.faces.new((verts[j][i], verts[j][i + 1], verts[j + 1][i + 1], verts[j + 1][i]))
            f.smooth = True
            for lp, uvc in zip(f.loops, [(i/nx, j/ny), ((i+1)/nx, j/ny), ((i+1)/nx, (j+1)/ny), (i/nx, (j+1)/ny)]):
                lp[uv].uv = uvc
    m = bpy.data.meshes.new(name)
    bm.to_mesh(m)
    bm.free()
    o = bpy.data.objects.new(name, m)
    bpy.context.scene.collection.objects.link(o)
    return o

alpha_custom = {
    "leaf_autumn": "leaf",
    "leaf_beech": "leaf",
    "leaf_birch": "leaf",
    "feather_eagle": "feather",
    "feather_grey": "feather",
    "feather_raven": "feather",
    "xccibga": "decal",
}

manifest = {}
if out_manifest.exists():
    try:
        manifest = json.loads(out_manifest.read_text(encoding="utf-8"))
    except Exception:
        manifest = {}

for folder in sorted(p for p in mat_root.iterdir() if p.is_dir()):
    mid = folder.name.lower()
    if only_ids and mid not in only_ids:
        continue
    fbx_file = pick_best_fbx(folder)
    is_custom = mid in alpha_custom
    if not fbx_file and not is_custom:
        continue
    # Read materials_db again? No, match folder.name explicitly
    mat_info = by_id.get(mid)
    if not mat_info:
        print(f"[SKIP] {mid}: not in db", flush=True)
        continue
    # Reset scene safely
    bpy.ops.wm.read_factory_settings(use_empty=True)
    # Re-ensure script sees fresh bpy.context.scene
    mesh_objs = []
    source_type = ""
    source_file = ""

    if fbx_file:
        bpy.ops.import_scene.fbx(filepath=str(fbx_file), use_image_search=False, use_anim=False)
        mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
        source_type = "fbx"
        source_file = fbx_file.name
    elif is_custom:
        o = make_curved_card(f"{mid}_Mesh", alpha_custom[mid])
        mesh_objs = [o]
        source_type = "generated_" + alpha_custom[mid]
        source_file = f"{mid}.blend"

    if not mesh_objs:
        continue

    mat = bridge._build_pbr_material(mat_info, str(root))
    mat.use_backface_culling = False
    bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf and "Subsurface Weight" in bsdf.inputs:
        bsdf.inputs["Subsurface Weight"].default_value = 0.0
    for o in mesh_objs:
        if not o.data.materials:
            o.data.materials.append(mat)
        else:
            o.data.materials[0] = mat

    setup_studio(mesh_objs)
    for scr in bpy.data.screens:
        for area in scr.areas:
            if area.type == "VIEW_3D":
                sp = area.spaces.active
                sp.shading.type = "MATERIAL"
                sp.shading.use_scene_lights = True
                sp.shading.use_scene_world = True
    blend_path = out_blend_dir / f"{mid}.blend"
    png_path = out_png_dir / f"{mid}.png"
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))
    bpy.context.scene.render.filepath = str(png_path)
    bpy.ops.render.render(write_still=True)

    manifest[mid] = {
        "id": mid,
        "source_type": source_type,
        "source_file": source_file,
        "blend": f"assets/preview_meshes/{mid}.blend",
        "preview": f"cache/mesh_previews/{mid}.png",
        "has_alpha": bool(mat_info.get("has_alpha", False)),
        "fbx_count": len(list(folder.glob("*.fbx"))),
    }
    print(f"[OK] {mid} ({source_type}: {source_file}) -> {png_path.name}", flush=True)

out_manifest.write_text(json.dumps(manifest, indent=2, ensure_ascii=False), encoding="utf-8")
print(f"DONE: {len(manifest)} meshes built and rendered.")
