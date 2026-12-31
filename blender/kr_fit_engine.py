"""KR Material Studio V_2 - Universal Geometry Fitting & Rig Transfer Engine.
Generalizes proven BVHTree, Laplacian smoothing, collision-drape, and barycentric
weight-transfer algorithms from KR-Garment-Studio to ANY arbitrary meshes:
  - surface-fit  : Conform any source mesh onto any target mesh surface with clearance
  - contact-fit  : Generate rigid form-fitting shells (armor, robot plating, vehicle panels, covers)
  - physics-fit  : Drape any flexible surface over any rigid target using Blender Cloth + Collision
  - rig-transfer : Transfer armature skeleton + normalized barycentric skinning weights to any mesh
"""
import json
import math
import sys
import time
from pathlib import Path

import bpy
import bmesh
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree


def get_arg(args, name, default=""):
    if name in args:
        i = args.index(name)
        if i + 1 < len(args):
            return args[i + 1]
    return default


def import_any_mesh(fp: Path, role: str):
    if not fp.is_file():
        raise FileNotFoundError(f"{role} not found: {fp}")
    before = set(bpy.data.objects)
    ext = fp.suffix.lower()
    if ext in (".glb", ".gltf"):
        bpy.ops.import_scene.gltf(filepath=str(fp))
    elif ext == ".fbx":
        bpy.ops.import_scene.fbx(filepath=str(fp))
    elif ext == ".obj":
        bpy.ops.wm.obj_import(filepath=str(fp))
    elif ext == ".blend":
        with bpy.data.libraries.load(str(fp), link=False) as (data_from, data_to):
            data_to.objects = list(data_from.objects)
        for o in data_to.objects:
            if o is not None:
                bpy.context.collection.objects.link(o)
    else:
        raise ValueError(f"Unsupported format for {role}: {ext}")
    added = [o for o in bpy.data.objects if o not in before]
    meshes = [o for o in added if o.type == "MESH"]
    rigs = [o for o in added if o.type == "ARMATURE"]
    if not meshes:
        raise ValueError(f"No mesh objects found in {role}: {fp}")
    return meshes, rigs


def join_meshes(meshes, name: str):
    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        o.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    ob = bpy.context.active_object
    ob.name = name
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    return ob


def build_bvh(ob):
    ob.data.calc_loop_triangles()
    verts = [ob.matrix_world @ v.co for v in ob.data.vertices]
    tris = [tuple(t.vertices) for t in ob.data.loop_triangles]
    return BVHTree.FromPolygons(verts, tris, all_triangles=True), verts, tris


def mesh_clearance_stats(src_ob, bvh):
    dists = []
    penetrations = 0
    for v in src_ob.data.vertices:
        p = src_ob.matrix_world @ v.co
        loc, nrm, _, dist = bvh.find_nearest(p)
        if loc is None:
            continue
        signed = (p - loc).dot(nrm)
        dists.append(signed)
        if signed < 0.0:
            penetrations += 1
    if not dists:
        return {"min_clearance_mm": 0.0, "mean_clearance_mm": 0.0, "max_clearance_mm": 0.0, "penetrations": 0}
    return {
        "min_clearance_mm": round(min(dists) * 1000.0, 3),
        "mean_clearance_mm": round((sum(dists) / len(dists)) * 1000.0, 3),
        "max_clearance_mm": round(max(dists) * 1000.0, 3),
        "penetrations": int(penetrations),
    }


def laplacian_smooth_coords(ob, iterations: int, factor: float = 0.35):
    if iterations <= 0:
        return
    adj = [[] for _ in ob.data.vertices]
    for e in ob.data.edges:
        a, b = e.vertices
        adj[a].append(b)
        adj[b].append(a)
    for _ in range(iterations):
        cur = [v.co.copy() for v in ob.data.vertices]
        for i, nbs in enumerate(adj):
            if not nbs:
                continue
            avg = Vector((0.0, 0.0, 0.0))
            for j in nbs:
                avg += cur[j]
            avg /= len(nbs)
            ob.data.vertices[i].co = cur[i].lerp(avg, factor)
    ob.data.update()


def cleanup_orphan_images():
    for im in list(bpy.data.images):
        if not im.packed_file and im.source == "FILE" and im.filepath:
            if not Path(bpy.path.abspath(im.filepath)).is_file():
                bpy.data.images.remove(im)


def ensure_box_uvs(ob):
    if not ob.data.uv_layers:
        ob.data.uv_layers.new(name="UVMap")
    uv_layer = ob.data.uv_layers.active.data
    verts = ob.data.vertices
    for poly in ob.data.polygons:
        n = poly.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for li in poly.loop_indices:
            v = verts[ob.data.loops[li].vertex_index].co
            if az >= ax and az >= ay:
                uv_layer[li].uv = (v.x, v.y)
            elif ax >= ay:
                uv_layer[li].uv = (v.y, v.z)
            else:
                uv_layer[li].uv = (v.x, v.z)


def export_objects(objs, out_dir: Path, stem: str, fmts=("obj", "glb", "fbx")):
    out_dir.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    cleanup_orphan_images()
    try:
        bpy.ops.file.pack_all()
    except RuntimeError:
        pass
    out = {}
    if "obj" in fmts:
        p = out_dir / f"{stem}.obj"
        bpy.ops.wm.obj_export(filepath=str(p), export_selected_objects=True, export_materials=True, export_uv=True, export_normals=True)
        out["obj"] = str(p)
    if "glb" in fmts:
        p = out_dir / f"{stem}.glb"
        bpy.ops.export_scene.gltf(filepath=str(p), use_selection=True, export_format="GLB", export_texcoords=True, export_normals=True, export_materials="EXPORT")
        out["glb"] = str(p)
    if "fbx" in fmts:
        p = out_dir / f"{stem}.fbx"
        bpy.ops.export_scene.fbx(filepath=str(p), use_selection=True, path_mode="COPY", embed_textures=True, add_leaf_bones=False)
        out["fbx"] = str(p)
    if "blend" in fmts:
        p = out_dir / f"{stem}.blend"
        bpy.context.preferences.filepaths.save_version = 0
        bpy.ops.wm.save_as_mainfile(filepath=str(p))
        out["blend"] = str(p)
    return out


def render_preview(objs, target_obj, out_png: Path):
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.resolution_x = 640
    sc.render.resolution_y = 640
    w = bpy.data.worlds.new("FitWorld")
    sc.world = w
    w.node_tree.nodes["Background"].inputs[0].default_value = (0.18, 0.21, 0.26, 1.0)
    all_m = [o for o in objs if o.type == "MESH"]
    if target_obj and target_obj not in all_m:
        all_m.append(target_obj)
    pts = [o.matrix_world @ Vector(v) for o in all_m for v in o.bound_box]
    mn = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    mx = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    ctr = (mn + mx) * 0.5
    sz = max(0.2, max(mx.x - mn.x, mx.y - mn.y, mx.z - mn.z))
    cd = bpy.data.cameras.new("FitCam")
    cam = bpy.data.objects.new("FitCam", cd)
    sc.collection.objects.link(cam)
    cam.location = ctr + Vector((sz * 1.45, -sz * 1.7, sz * 0.55))
    cam.rotation_euler = (ctr - cam.location).to_track_quat("-Z", "Y").to_euler()
    sc.camera = cam
    ld = bpy.data.lights.new("Sun", type="SUN")
    ld.energy = 3.2
    lo = bpy.data.objects.new("Sun", ld)
    sc.collection.objects.link(lo)
    lo.rotation_euler = (0.7, 0.3, 0.4)
    # Make preview clearly distinguish target (dark matte) vs fitted result (bright)
    if target_obj and target_obj != objs[0]:
        tm = bpy.data.materials.new("KR_PreviewTarget")
        tb = tm.node_tree.nodes.get("Principled BSDF")
        if tb:
            tb.inputs["Base Color"].default_value = (0.14, 0.16, 0.20, 1.0)
            tb.inputs["Roughness"].default_value = 0.85
        target_obj.data.materials.clear()
        target_obj.data.materials.append(tm)
    for o in objs:
        if o.type == "MESH" and not o.data.materials:
            fm = bpy.data.materials.new("KR_PreviewFit")
            fb = fm.node_tree.nodes.get("Principled BSDF")
            if fb:
                fb.inputs["Base Color"].default_value = (0.28, 0.56, 0.88, 1.0)
                fb.inputs["Metallic"].default_value = 0.25
                fb.inputs["Roughness"].default_value = 0.35
            o.data.materials.append(fm)
    out_png.parent.mkdir(parents=True, exist_ok=True)
    sc.render.filepath = str(out_png)
    bpy.ops.render.render(write_still=True)


def run_surface_fit(args):
    t0 = time.perf_counter()
    target_fp = Path(get_arg(args, "--target"))
    source_fp = Path(get_arg(args, "--source"))
    out_dir = Path(get_arg(args, "--output"))
    clearance_m = float(get_arg(args, "--clearance-mm", "4.0")) / 1000.0
    smooth_it = int(get_arg(args, "--smooth", "3"))
    mode = get_arg(args, "--mode", "nearest")

    bpy.ops.wm.read_factory_settings(use_empty=True)
    t_meshes, _ = import_any_mesh(target_fp, "target")
    s_meshes, _ = import_any_mesh(source_fp, "source")
    target = join_meshes(t_meshes, "KR_Target")
    source = join_meshes(s_meshes, "KR_SurfaceFit")

    bvh, _, _ = build_bvh(target)
    before = mesh_clearance_stats(source, bvh)

    inv_s = source.matrix_world.inverted()
    for v in source.data.vertices:
        p = source.matrix_world @ v.co
        if mode == "normal":
            wn = (source.matrix_world.to_3x3() @ v.normal).normalized()
            loc, nrm, _, _ = bvh.ray_cast(p, wn)
            if loc is None:
                loc, nrm, _, _ = bvh.ray_cast(p, -wn)
            if loc is None:
                loc, nrm, _, _ = bvh.find_nearest(p)
        else:
            loc, nrm, _, _ = bvh.find_nearest(p)
        if loc is not None:
            new_p = loc + nrm * clearance_m
            v.co = inv_s @ new_p
    source.data.update()

    if smooth_it > 0:
        laplacian_smooth_coords(source, smooth_it, 0.35)
        # Re-enforce minimum clearance after smoothing (prevents concave penetrations!)
        for v in source.data.vertices:
            p = source.matrix_world @ v.co
            loc, nrm, _, _ = bvh.find_nearest(p)
            if loc is not None:
                signed = (p - loc).dot(nrm)
                if signed < clearance_m:
                    v.co = inv_s @ (loc + nrm * clearance_m)
        source.data.update()

    ensure_box_uvs(source)
    after = mesh_clearance_stats(source, bvh)
    exports = export_objects([source], out_dir, "surface_fit", ("obj", "glb", "fbx", "blend"))
    prev = out_dir / "surface_fit_preview.png"
    render_preview([source], target, prev)
    return {
        "ok": True, "op": "surface-fit", "mode": mode,
        "clearance_mm": clearance_m * 1000.0, "smooth": smooth_it,
        "vertices": len(source.data.vertices), "faces": len(source.data.polygons),
        "before": before, "after": after,
        "exports": exports, "preview": str(prev),
        "seconds": round(time.perf_counter() - t0, 3),
    }


def run_contact_fit(args):
    t0 = time.perf_counter()
    target_fp = Path(get_arg(args, "--target"))
    out_dir = Path(get_arg(args, "--output"))
    region = get_arg(args, "--region", "all")
    z_min = float(get_arg(args, "--z-min", "0.0"))
    z_max = float(get_arg(args, "--z-max", "1.0"))
    offset_m = float(get_arg(args, "--offset-mm", "4.0")) / 1000.0
    thick_m = float(get_arg(args, "--thickness-mm", "6.0")) / 1000.0
    bevel_m = float(get_arg(args, "--bevel-mm", "1.5")) / 1000.0
    smooth_it = int(get_arg(args, "--smooth", "2"))

    bpy.ops.wm.read_factory_settings(use_empty=True)
    t_meshes, _ = import_any_mesh(target_fp, "target")
    target = join_meshes(t_meshes, "KR_Target")
    bvh, _, _ = build_bvh(target)

    # Compute world Z bounds for normalized region filtering
    ws = [target.matrix_world @ v.co for v in target.data.vertices]
    z0, z1 = min(p.z for p in ws), max(p.z for p in ws)
    y0, y1 = min(p.y for p in ws), max(p.y for p in ws)
    yc = 0.5 * (y0 + y1)
    zh = max(1e-5, z1 - z0)

    # Duplicate target into shell and keep requested region
    shell = target.copy()
    shell.data = target.data.copy()
    shell.name = "KR_ContactFit_Shell"
    bpy.context.collection.objects.link(shell)

    bm = bmesh.new()
    bm.from_mesh(shell.data)
    bm.faces.ensure_lookup_table()
    to_del = []
    for f in bm.faces:
        c = shell.matrix_world @ f.calc_center_median()
        zt = (c.z - z0) / zh
        keep = True
        if region == "top":
            keep = (f.normal.z > 0.25)
        elif region == "front":
            keep = (c.y <= yc)
        elif region == "back":
            keep = (c.y >= yc)
        elif region == "band":
            keep = (z_min <= zt <= z_max)
        if not keep:
            to_del.append(f)
    if to_del:
        bmesh.ops.delete(bm, geom=to_del, context="FACES")
    bm.to_mesh(shell.data)
    bm.free()
    if len(shell.data.polygons) == 0:
        raise ValueError(f"Contact Fit region '{region}' selected 0 faces")

    # Smooth outward offset (like armor plating / robot cowling / mechanical shroud)
    for v in shell.data.vertices:
        v.co = v.co + v.normal * offset_m
    shell.data.update()
    if smooth_it > 0:
        laplacian_smooth_coords(shell, smooth_it, 0.35)

    # Solidify outward to rigid manifold wall thickness
    bpy.ops.object.select_all(action="DESELECT")
    shell.select_set(True)
    bpy.context.view_layer.objects.active = shell
    sol = shell.modifiers.new("ContactThickness", "SOLIDIFY")
    sol.thickness = thick_m
    sol.offset = 1.0  # outward only — preserves inner clearance!
    sol.use_even_offset = True
    bpy.ops.object.modifier_apply(modifier=sol.name)

    if bevel_m > 0.0:
        bv = shell.modifiers.new("ContactBevel", "BEVEL")
        bv.width = bevel_m
        bv.segments = 2
        bv.limit_method = "ANGLE"
        bv.angle_limit = math.radians(35.0)
        bpy.ops.object.modifier_apply(modifier=bv.name)

    # Enforce strict non-negative clearance against target BVH (zero penetrations!)
    inv_sh = shell.matrix_world.inverted()
    for v in shell.data.vertices:
        p = shell.matrix_world @ v.co
        loc, nrm, _, _ = bvh.find_nearest(p)
        if loc is not None and (p - loc).dot(nrm) < offset_m:
            v.co = inv_sh @ (loc + nrm * offset_m)
    shell.data.update()

    # Ensure metallic-painted armor preview material if none exists
    mat = bpy.data.materials.new("KR_ContactFit_Mat")
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (0.34, 0.44, 0.56, 1.0)
        bsdf.inputs["Metallic"].default_value = 0.72
        bsdf.inputs["Roughness"].default_value = 0.34
    shell.data.materials.clear()
    shell.data.materials.append(mat)

    ensure_box_uvs(shell)
    stats = mesh_clearance_stats(shell, bvh)
    exports = export_objects([shell], out_dir, "contact_fit", ("obj", "glb", "fbx", "blend"))
    prev = out_dir / "contact_fit_preview.png"
    render_preview([shell], target, prev)
    return {
        "ok": True, "op": "contact-fit", "region": region,
        "offset_mm": offset_m * 1000.0, "thickness_mm": thick_m * 1000.0, "bevel_mm": bevel_m * 1000.0,
        "vertices": len(shell.data.vertices), "faces": len(shell.data.polygons),
        "clearance": stats, "exports": exports, "preview": str(prev),
        "seconds": round(time.perf_counter() - t0, 3),
    }


def run_physics_fit(args):
    t0 = time.perf_counter()
    target_fp = Path(get_arg(args, "--target"))
    source_fp = Path(get_arg(args, "--source"))
    out_dir = Path(get_arg(args, "--output"))
    frames = max(6, int(get_arg(args, "--frames", "24")))
    mass = float(get_arg(args, "--mass", "0.35"))
    tension = float(get_arg(args, "--tension", "15.0"))
    bending = float(get_arg(args, "--bending", "5.0"))
    coll_m = float(get_arg(args, "--collision-mm", "3.0")) / 1000.0

    bpy.ops.wm.read_factory_settings(use_empty=True)
    t_meshes, _ = import_any_mesh(target_fp, "target")
    s_meshes, _ = import_any_mesh(source_fp, "source")
    target = join_meshes(t_meshes, "KR_Collider")
    cloth = join_meshes(s_meshes, "KR_PhysicsDrape")

    bvh, _, _ = build_bvh(target)
    before = mesh_clearance_stats(cloth, bvh)

    # Elevate and center flexible cloth above target bbox
    t_pts = [target.matrix_world @ v.co for v in target.data.vertices]
    s_pts = [cloth.matrix_world @ v.co for v in cloth.data.vertices]
    t_cx = 0.5 * (min(p.x for p in t_pts) + max(p.x for p in t_pts))
    t_cy = 0.5 * (min(p.y for p in t_pts) + max(p.y for p in t_pts))
    s_cx = 0.5 * (min(p.x for p in s_pts) + max(p.x for p in s_pts))
    s_cy = 0.5 * (min(p.y for p in s_pts) + max(p.y for p in s_pts))
    tz_max = max(p.z for p in t_pts)
    sz_min = min(p.z for p in s_pts)
    cloth.location.x += (t_cx - s_cx)
    cloth.location.y += (t_cy - s_cy)
    if sz_min < tz_max + 0.02 or sz_min > tz_max + 0.35:
        cloth.location.z += (tz_max + 0.05) - sz_min
    bpy.ops.object.select_all(action="DESELECT")
    cloth.select_set(True)
    bpy.context.view_layer.objects.active = cloth
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

    # Add real Blender Collision & Cloth modifiers
    col_mod = target.modifiers.new("KR_Collision", "COLLISION")
    target.collision.thickness_outer = coll_m
    target.collision.cloth_friction = 8.0

    cl_mod = cloth.modifiers.new("KR_Cloth", "CLOTH")
    cs = cl_mod.settings
    cs.mass = mass
    cs.tension_stiffness = tension
    cs.compression_stiffness = tension
    cs.bending_stiffness = bending
    cs.quality = 6
    col_s = cl_mod.collision_settings
    col_s.use_collision = True
    col_s.distance_min = coll_m
    col_s.collision_quality = 4

    sc = bpy.context.scene
    sc.frame_start = 1
    sc.frame_end = frames
    for fr in range(1, frames + 1):
        sc.frame_set(fr)

    # Bake evaluated draped geometry into final static mesh
    dg = bpy.context.evaluated_depsgraph_get()
    eval_obj = cloth.evaluated_get(dg)
    new_mesh = bpy.data.meshes.new_from_object(eval_obj)
    cloth.modifiers.remove(cl_mod)
    cloth.data = new_mesh
    cloth.name = "KR_PhysicsFit"
    bpy.context.view_layer.update()

    # Final safety clamp against minor residual penetrations
    inv_c = cloth.matrix_world.inverted()
    for v in cloth.data.vertices:
        p = cloth.matrix_world @ v.co
        loc, nrm, _, _ = bvh.find_nearest(p)
        if loc is not None and (p - loc).dot(nrm) < coll_m:
            v.co = inv_c @ (loc + nrm * coll_m)
    cloth.data.update()

    ensure_box_uvs(cloth)
    after = mesh_clearance_stats(cloth, bvh)
    exports = export_objects([cloth], out_dir, "physics_fit", ("obj", "glb", "fbx", "blend"))
    prev = out_dir / "physics_fit_preview.png"
    render_preview([cloth], target, prev)
    return {
        "ok": True, "op": "physics-fit", "frames": frames,
        "mass": mass, "tension": tension, "bending": bending, "collision_mm": coll_m * 1000.0,
        "vertices": len(cloth.data.vertices), "faces": len(cloth.data.polygons),
        "before": before, "after": after,
        "exports": exports, "preview": str(prev),
        "seconds": round(time.perf_counter() - t0, 3),
    }


def run_rig_transfer(args):
    t0 = time.perf_counter()
    rig_fp = Path(get_arg(args, "--rig-source"))
    target_fp = Path(get_arg(args, "--target"))
    out_dir = Path(get_arg(args, "--output"))
    max_inf = max(1, min(8, int(get_arg(args, "--max-influences", "4"))))
    smooth_it = int(get_arg(args, "--smooth", "2"))

    bpy.ops.wm.read_factory_settings(use_empty=True)
    r_meshes, rigs = import_any_mesh(rig_fp, "rig-source")
    if not rigs:
        raise ValueError(f"No armature found in rig-source: {rig_fp}")
    rig = rigs[0]
    bone_names = {b.name for b in rig.data.bones}

    # Filter out glTF bone-display helper meshes (e.g. 'Icosphere') so vertex groups are never lost!
    weighted_r = [o for o in r_meshes if any(g.name in bone_names for g in o.vertex_groups)]
    if not weighted_r:
        raise ValueError("No weighted meshes matching armature bones found in rig-source")
    for o in r_meshes:
        if o not in weighted_r:
            bpy.data.objects.remove(o, do_unlink=True)
    ref_mesh = join_meshes(weighted_r, "KR_RigRef")

    t_meshes, _ = import_any_mesh(target_fp, "target")
    dst = join_meshes(t_meshes, "KR_RiggedTarget")
    bvh, _, _ = build_bvh(ref_mesh)

    # Barycentric nearest-triangle weight transfer (generalized from KR-Garment-Studio contact_fit.py!)
    transferred = []
    ref_verts = [ref_mesh.matrix_world @ v.co for v in ref_mesh.data.vertices]
    ref_w = [
        {ref_mesh.vertex_groups[g.group].name: g.weight for g in v.groups if g.weight > 1e-6 and ref_mesh.vertex_groups[g.group].name in bone_names}
        for v in ref_mesh.data.vertices
    ]
    for v in dst.data.vertices:
        p = dst.matrix_world @ v.co
        loc, _, tri_idx, _ = bvh.find_nearest(p)
        if loc is None:
            transferred.append({})
            continue
        tri = ref_mesh.data.loop_triangles[tri_idx]
        i0, i1, i2 = tri.vertices
        a, b, c = ref_verts[i0], ref_verts[i1], ref_verts[i2]
        u, vv, w = b - a, c - a, loc - a
        d00, d01, d11 = u.dot(u), u.dot(vv), vv.dot(vv)
        d20, d21 = w.dot(u), w.dot(vv)
        den = d00 * d11 - d01 * d01
        if abs(den) < 1e-20:
            bs = (1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0)
        else:
            yb = (d11 * d20 - d01 * d21) / den
            zb = (d00 * d21 - d01 * d20) / den
            bs = (max(0.0, 1.0 - yb - zb), max(0.0, yb), max(0.0, zb))
            s = sum(bs) or 1.0
            bs = (bs[0] / s, bs[1] / s, bs[2] / s)
        acc = {}
        for idx, wt in zip((i0, i1, i2), bs):
            for bn, bw in ref_w[idx].items():
                acc[bn] = acc.get(bn, 0.0) + bw * wt
        transferred.append(acc)

    # Topology-local Laplacian smoothing of skinning weights
    if smooth_it > 0:
        adj = [[] for _ in dst.data.vertices]
        for e in dst.data.edges:
            a, b = e.vertices
            adj[a].append(b)
            adj[b].append(a)
        for _ in range(smooth_it):
            nxt = []
            for i, wm in enumerate(transferred):
                if not adj[i]:
                    nxt.append(wm)
                    continue
                acc = {k: v * 0.65 for k, v in wm.items()}
                share = 0.35 / len(adj[i])
                for j in adj[i]:
                    for k, v in transferred[j].items():
                        acc[k] = acc.get(k, 0.0) + v * share
                nxt.append(acc)
            transferred = nxt

    # Keep top max_inf bones & normalize to sum == 1.0
    dst.vertex_groups.clear()
    vg_map = {}
    weighted_verts = 0
    for vi, wm in enumerate(transferred):
        if not wm:
            continue
        top = sorted(wm.items(), key=lambda kv: -kv[1])[:max_inf]
        s = sum(v for _, v in top)
        if s <= 1e-8:
            continue
        weighted_verts += 1
        for bn, bw in top:
            vg = vg_map.get(bn)
            if vg is None:
                vg = dst.vertex_groups.new(name=bn)
                vg_map[bn] = vg
            vg.add([vi], bw / s, "REPLACE")

    # Parent target mesh to transferred armature with preserve-world matrix
    mw = dst.matrix_world.copy()
    dst.parent = rig
    dst.matrix_parent_inverse = rig.matrix_world.inverted()
    dst.matrix_world = mw
    arm_mod = dst.modifiers.new("KR_RigTransfer", "ARMATURE")
    arm_mod.object = rig

    # Remove reference mesh before export so output holds ONLY target + transferred rig
    bpy.data.objects.remove(ref_mesh, do_unlink=True)
    ensure_box_uvs(dst)
    exports = export_objects([rig, dst], out_dir, "rig_transfer", ("glb", "fbx", "blend"))
    prev = out_dir / "rig_transfer_preview.png"
    render_preview([dst], None, prev)
    return {
        "ok": True, "op": "rig-transfer",
        "bones_total": len(bone_names), "bones_used": len(vg_map),
        "vertices": len(dst.data.vertices), "weighted_vertices": weighted_verts,
        "weighted_ratio": round(weighted_verts / max(1, len(dst.data.vertices)), 4),
        "max_influences": max_inf, "smooth": smooth_it,
        "exports": exports, "preview": str(prev),
        "seconds": round(time.perf_counter() - t0, 3),
    }


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    cmd = args[0]
    try:
        if cmd == "surface-fit":
            res = run_surface_fit(args)
        elif cmd == "contact-fit":
            res = run_contact_fit(args)
        elif cmd == "physics-fit":
            res = run_physics_fit(args)
        elif cmd == "rig-transfer":
            res = run_rig_transfer(args)
        else:
            res = {"ok": False, "error": f"unknown fit command: {cmd}"}
            print(json.dumps(res))
            sys.exit(1)
        print(json.dumps(res))
    except Exception as e:
        print(json.dumps({"ok": False, "op": cmd, "error": str(e)}))
        sys.exit(1)


if __name__ == "__main__":
    main()
