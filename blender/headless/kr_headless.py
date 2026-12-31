import bpy
import json
import shutil
import sys
from pathlib import Path

# Reuse exact PBR builder from KR Material Bridge addon
addon_dir = Path(__file__).resolve().parents[1] / "kr_material_bridge"
sys.path.insert(0, str(addon_dir))
import __init__ as bridge


def get_arg(args, name, default=""):
    if name in args:
        idx = args.index(name)
        if idx + 1 < len(args):
            return args[idx + 1]
    return default


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    cmd = args[0]

    if cmd == "install-addon":
        src = Path(args[1])
        dst = Path(bpy.utils.user_resource("SCRIPTS", path="addons")) / "kr_material_bridge"
        dst.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src / "__init__.py", dst / "__init__.py")
        print(json.dumps({"ok": True, "installed_to": str(dst)}))
        return

    db_path = Path(get_arg(args, "--db"))
    mroot = get_arg(args, "--root")
    db = json.loads(db_path.read_text(encoding="utf-8"))
    by_id = {m["id"].lower(): m for m in db.get("materials", [])}

    if cmd == "apply":
        blend_in = get_arg(args, "--blend")
        blend_out = get_arg(args, "--output")
        mat_id = get_arg(args, "--material").lower()
        obj_name = get_arg(args, "--object")
        slot = int(get_arg(args, "--slot", "0"))
        bpy.ops.wm.open_mainfile(filepath=blend_in)
        o = bpy.data.objects.get(obj_name)
        if not o or o.type != "MESH":
            print(json.dumps({"ok": False, "error_code": 4, "error": f"object not found: {obj_name}"}))
            sys.exit(1)
        if mat_id not in by_id:
            print(json.dumps({"ok": False, "error_code": 4, "error": f"material not found: {mat_id}"}))
            sys.exit(1)
        mat = bridge._build_pbr_material(by_id[mat_id], mroot)
        while len(o.material_slots) <= slot:
            o.data.materials.append(None)
        o.material_slots[slot].material = mat
        Path(blend_out).parent.mkdir(parents=True, exist_ok=True)
        bpy.context.preferences.filepaths.save_version = 0
        bpy.ops.wm.save_as_mainfile(filepath=blend_out)
        print(json.dumps({"ok": True, "object": o.name, "material": mat.name, "slot": slot, "output": blend_out}))
        return

    if cmd == "apply-batch":
        blend_in = get_arg(args, "--blend")
        blend_out = get_arg(args, "--output")
        batch = json.loads(Path(get_arg(args, "--batch")).read_text(encoding="utf-8"))
        bpy.ops.wm.open_mainfile(filepath=blend_in)
        done = []
        for it in batch.get("assignments", []):
            o = bpy.data.objects.get(it["object"])
            mid = it["material"].lower()
            if not o or mid not in by_id:
                print(json.dumps({"ok": False, "error_code": 4, "error": f"invalid assignment: {it}"}))
                sys.exit(1)
            mat = bridge._build_pbr_material(by_id[mid], mroot)
            slot = int(it.get("slot", 0))
            while len(o.material_slots) <= slot:
                o.data.materials.append(None)
            o.material_slots[slot].material = mat
            done.append({"object": o.name, "material": mat.name, "slot": slot})
        Path(blend_out).parent.mkdir(parents=True, exist_ok=True)
        bpy.context.preferences.filepaths.save_version = 0
        bpy.ops.wm.save_as_mainfile(filepath=blend_out)
        print(json.dumps({"ok": True, "applied": len(done), "output": blend_out, "results": done}))
        return

    if cmd == "export-asset":
        mat_id = get_arg(args, "--material").lower()
        out_dir = Path(get_arg(args, "--output"))
        out_dir.mkdir(parents=True, exist_ok=True)
        bpy.ops.wm.read_factory_settings(use_empty=True)
        mat = bridge._build_pbr_material(by_id[mat_id], mroot)
        mat.asset_mark()
        mat.asset_generate_preview()
        out_file = out_dir / f"{mat_id}.blend"
        bpy.context.preferences.filepaths.save_version = 0
        bpy.ops.wm.save_as_mainfile(filepath=str(out_file))
        print(json.dumps({"ok": True, "asset": str(out_file), "material": mat.name}))
        return

    if cmd == "export-library":
        out_file = Path(get_arg(args, "--output"))
        pack = "--pack-textures" in args
        out_file.parent.mkdir(parents=True, exist_ok=True)
        bpy.ops.wm.read_factory_settings(use_empty=True)
        count = 0
        for m in db.get("materials", []):
            mat = bridge._build_pbr_material(m, mroot)
            mat.asset_mark()
            count += 1
        if pack:
            bpy.ops.file.pack_all()
        bpy.context.preferences.filepaths.save_version = 0
        bpy.ops.wm.save_as_mainfile(filepath=str(out_file))
        print(json.dumps({"ok": True, "library": str(out_file), "materials": count, "packed": pack}))
        return

    if cmd in ("export-mesh", "export-custom-mesh"):
        import numpy as np
        import tempfile
        mat_id = get_arg(args, "--material").lower()
        fmt = get_arg(args, "--format", "glb").lower()
        out_arg = Path(get_arg(args, "--output"))
        custom_obj = get_arg(args, "--obj", "")
        tex_dir_arg = get_arg(args, "--tex-dir", "")
        if fmt not in ("fbx", "glb", "obj", "all"):
            print(json.dumps({"ok": False, "error_code": 1, "error": f"unsupported format: {fmt}"}))
            sys.exit(1)
        out_dir = out_arg if out_arg.suffix == "" else out_arg.parent
        out_dir.mkdir(parents=True, exist_ok=True)

        if cmd == "export-custom-mesh" and custom_obj:
            obj_in = Path(custom_obj)
            if not obj_in.is_file():
                print(json.dumps({"ok": False, "error_code": 4, "error": f"obj not found: {custom_obj}"}))
                sys.exit(1)
            bpy.ops.wm.read_factory_settings(use_empty=True)
            bpy.ops.wm.obj_import(filepath=str(obj_in), forward_axis="NEGATIVE_Z", up_axis="Y")
            meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
            if not meshes:
                print(json.dumps({"ok": False, "error_code": 4, "error": "no mesh in imported obj"}))
                sys.exit(1)
            mat_new = bpy.data.materials.get(mat_id) or bpy.data.materials.new(mat_id)
            for o in meshes:
                if not o.material_slots:
                    o.data.materials.append(mat_new)
                else:
                    o.material_slots[0].material = mat_new
        else:
            blend_src = Path(mroot) / "assets" / "preview_meshes" / f"{mat_id}.blend"
            if blend_src.is_file():
                bpy.ops.wm.open_mainfile(filepath=str(blend_src))
            else:
                if mat_id not in by_id:
                    print(json.dumps({"ok": False, "error_code": 4, "error": f"material not found: {mat_id}"}))
                    sys.exit(1)
                bpy.ops.wm.read_factory_settings(use_empty=True)
                bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=1.0)
                o = bpy.context.active_object
                o.name = mat_id
                mat = bridge._build_pbr_material(by_id[mat_id], mroot)
                o.data.materials.append(mat)

        # Ensure only mesh objects are selected
        bpy.ops.object.select_all(action="DESELECT")
        meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
        if not meshes:
            print(json.dumps({"ok": False, "error_code": 4, "error": "no mesh objects to export"}))
            sys.exit(1)
        for o in meshes:
            o.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]

        # Build clean, export-safe PBR material graph (direct BaseColor, real Normal, merged RGBA for red-channel Opacity!)
        minfo = by_id.get(mat_id, {})
        ch_map = minfo.get("channels", {})
        mdir = Path(mroot) / minfo.get("rel_path", f"Materials/{mat_id}")
        tex_dir = Path(tex_dir_arg) if tex_dir_arg else None

        def find_override(names):
            if not tex_dir or not tex_dir.is_dir():
                return None
            for nm in names:
                fp = tex_dir / nm
                if fp.is_file():
                    return fp
            return None

        def resolve_ch_file(*keys):
            for k in keys:
                if k in ch_map:
                    fp = mdir / ch_map[k]["file"]
                    if fp.is_file():
                        return fp
            return None

        bc_file = find_override([f"{mat_id}_BaseColor.png", "BaseColor.png", f"{mat_id}_BaseColor.jpg"]) or resolve_ch_file("BaseColor", "Albedo", "Diffuse")
        bc_rgba_override = find_override([f"{mat_id}_BaseColor_RGBA.png", "BaseColor_RGBA.png"])
        op_gray_override = find_override([f"{mat_id}_Opacity_Mask.png", "Opacity_Mask.png"])
        op_file = op_gray_override or resolve_ch_file("Alpha", "Opacity")
        rg_file = find_override([f"{mat_id}_Roughness.png", "Roughness.png"]) or resolve_ch_file("Roughness")
        mt_file = find_override([f"{mat_id}_Metallic.png", "Metallic.png"]) or resolve_ch_file("Metallic")
        nm_file = find_override([f"{mat_id}_Normal.png", "Normal.png"]) or resolve_ch_file("Normal_OpenGL", "Normal_DirectX")

        tmp_dir = Path(tempfile.mkdtemp(prefix="kr_export_"))
        rgba_file = bc_rgba_override
        op_gray_file = op_gray_override
        alpha_is_red_only = False
        auto_generated_tex = False

        # Automatic procedural PBR fallback ONLY when NO real BaseColor texture exists anywhere!
        if not bc_file and not rgba_file:
            auto_generated_tex = True
            W, H = 512, 512
            yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
            u, v = xx / W, yy / H
            h = (np.sin(u * 2 * np.pi * 4) * np.cos(v * 2 * np.pi * 4) * 0.25 +
                 np.sin(u * 2 * np.pi * 9 + 1.1) * np.cos(v * 2 * np.pi * 7 + 0.5) * 0.15 +
                 np.sin((u + v) * 2 * np.pi * 15) * 0.08 + 0.5)
            h = np.clip(h, 0.0, 1.0)
            bc_arr = np.dstack([0.36 + 0.28 * h, 0.34 + 0.26 * h, 0.30 + 0.24 * h, np.ones_like(h)]).astype(np.float32)
            im_a = bpy.data.images.new(f"{mat_id}_BaseColor_auto", width=W, height=H, alpha=False)
            im_a.colorspace_settings.name = "Non-Color"
            im_a.pixels.foreach_set(bc_arr.ravel())
            bc_file = tmp_dir / f"{mat_id}_BaseColor.png"
            im_a.filepath_raw = str(bc_file); im_a.file_format = "PNG"; im_a.save()
            bpy.data.images.remove(im_a)

            if not nm_file:
                gx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 3.0
                gy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 3.0
                nz = np.ones_like(h)
                nl = np.sqrt(gx * gx + gy * gy + nz * nz) + 1e-6
                nm_arr = np.dstack([(-gx / nl) * 0.5 + 0.5, (gy / nl) * 0.5 + 0.5, (nz / nl) * 0.5 + 0.5, np.ones_like(h)]).astype(np.float32)
                im_n = bpy.data.images.new(f"{mat_id}_Normal_auto", width=W, height=H, alpha=False)
                im_n.colorspace_settings.name = "Non-Color"
                im_n.pixels.foreach_set(nm_arr.ravel())
                nm_file = tmp_dir / f"{mat_id}_Normal.png"
                im_n.filepath_raw = str(nm_file); im_n.file_format = "PNG"; im_n.save()
                bpy.data.images.remove(im_n)

            if not rg_file:
                rv = np.clip(0.75 - h * 0.25, 0.2, 0.95)
                rg_arr = np.dstack([rv, rv, rv, np.ones_like(rv)]).astype(np.float32)
                im_r = bpy.data.images.new(f"{mat_id}_Roughness_auto", width=W, height=H, alpha=False)
                im_r.colorspace_settings.name = "Non-Color"
                im_r.pixels.foreach_set(rg_arr.ravel())
                rg_file = tmp_dir / f"{mat_id}_Roughness.png"
                im_r.filepath_raw = str(rg_file); im_r.file_format = "PNG"; im_r.save()
                bpy.data.images.remove(im_r)

        if not rgba_file and bc_file and op_file:
            # Load raw bytes (Non-Color) so sRGB stays 1:1 with zero double gamma
            im_bc = bpy.data.images.load(str(bc_file), check_existing=False)
            im_bc.colorspace_settings.name = "Non-Color"
            im_op = bpy.data.images.load(str(op_file), check_existing=False)
            im_op.colorspace_settings.name = "Non-Color"
            w, h = im_bc.size
            ow, oh = im_op.size
            if w > 0 and h > 0 and ow == w and oh == h:
                px_bc = np.empty(w * h * 4, dtype=np.float32)
                im_bc.pixels.foreach_get(px_bc)
                px_bc = px_bc.reshape(h, w, 4)

                px_op = np.empty(w * h * 4, dtype=np.float32)
                im_op.pixels.foreach_get(px_op)
                px_op = px_op.reshape(h, w, 4)

                rm = float(px_op[:, :, 0].mean())
                gm = float(px_op[:, :, 1].mean())
                bm = float(px_op[:, :, 2].mean())
                if rm > 0.01 and gm < rm * 0.25 and bm < rm * 0.25:
                    alpha_is_red_only = True
                    alpha_ch = px_op[:, :, 0]
                else:
                    alpha_ch = 0.2126 * px_op[:, :, 0] + 0.7152 * px_op[:, :, 1] + 0.0722 * px_op[:, :, 2]

                rgba = px_bc.copy()
                rgba[:, :, 3] = np.clip(alpha_ch, 0.0, 1.0)
                im_out = bpy.data.images.new(f"{mat_id}_BaseColor_RGBA", width=w, height=h, alpha=True)
                im_out.colorspace_settings.name = "Non-Color"
                im_out.pixels.foreach_set(rgba.ravel())
                rgba_file = tmp_dir / f"{mat_id}_BaseColor_RGBA.png"
                im_out.filepath_raw = str(rgba_file)
                im_out.file_format = "PNG"
                im_out.save()
                bpy.data.images.remove(im_out)

                if alpha_is_red_only:
                    opg = np.empty((h, w, 4), dtype=np.float32)
                    opg[:, :, 0] = alpha_ch
                    opg[:, :, 1] = alpha_ch
                    opg[:, :, 2] = alpha_ch
                    opg[:, :, 3] = 1.0
                    im_og = bpy.data.images.new(f"{mat_id}_Opacity_Mask", width=w, height=h, alpha=False)
                    im_og.colorspace_settings.name = "Non-Color"
                    im_og.pixels.foreach_set(opg.ravel())
                    op_gray_file = tmp_dir / f"{mat_id}_Opacity_Mask.png"
                    im_og.filepath_raw = str(op_gray_file)
                    im_og.file_format = "PNG"
                    im_og.save()
                    bpy.data.images.remove(im_og)
            bpy.data.images.remove(im_bc)
            bpy.data.images.remove(im_op)

        def rebuild_export_mat(mat, mode):
            nt = mat.node_tree
            nt.nodes.clear()
            out_n = nt.nodes.new("ShaderNodeOutputMaterial")
            bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
            bsdf.inputs["Metallic"].default_value = 0.0
            nt.links.new(bsdf.outputs["BSDF"], out_n.inputs["Surface"])

            def add_tex(fp, cs):
                if not fp or not Path(fp).is_file():
                    return None
                im = bpy.data.images.load(str(fp), check_existing=True)
                im.colorspace_settings.name = cs
                tx = nt.nodes.new("ShaderNodeTexImage")
                tx.image = im
                return tx

            bc_tex = add_tex(rgba_file or bc_file, "sRGB")
            if bc_tex:
                nt.links.new(bc_tex.outputs["Color"], bsdf.inputs["Base Color"])
                if rgba_file:
                    if mode == "glb":
                        # Trigger glTF 2.0 alphaMode=MASK (cutout foliage, no semi-transparent ghosting!)
                        gt = nt.nodes.new("ShaderNodeMath")
                        gt.operation = "GREATER_THAN"
                        gt.inputs[1].default_value = 0.5
                        nt.links.new(bc_tex.outputs["Alpha"], gt.inputs[0])
                        nt.links.new(gt.outputs["Value"], bsdf.inputs["Alpha"])
                    else:
                        nt.links.new(bc_tex.outputs["Alpha"], bsdf.inputs["Alpha"])
                    mat.use_backface_culling = False
            elif op_file:
                al_tex = add_tex(op_gray_file or op_file, "Non-Color")
                if al_tex:
                    nt.links.new(al_tex.outputs["Color"], bsdf.inputs["Alpha"])
                    mat.use_backface_culling = False

            rg_tex = add_tex(rg_file, "Non-Color")
            if rg_tex:
                nt.links.new(rg_tex.outputs["Color"], bsdf.inputs["Roughness"])

            mt_tex = add_tex(mt_file, "Non-Color")
            if mt_tex:
                nt.links.new(mt_tex.outputs["Color"], bsdf.inputs["Metallic"])

            nm_tex = add_tex(nm_file, "Non-Color")
            if nm_tex:
                nm = nt.nodes.new("ShaderNodeNormalMap")
                nt.links.new(nm_tex.outputs["Color"], nm.inputs["Color"])
                nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])

        target_mats = []
        for o in meshes:
            for sl in o.material_slots:
                if sl.material and sl.material not in target_mats:
                    target_mats.append(sl.material)

        fmts = ["fbx", "glb", "obj"] if fmt == "all" else [fmt]
        results = []
        try:
            for f_one in fmts:
                for m in target_mats:
                    rebuild_export_mat(m, f_one)
                if f_one in ("fbx", "glb"):
                    # Drop orphaned missing image datablocks left over from imported .mtl files
                    for _im in list(bpy.data.images):
                        if not _im.packed_file and _im.source == "FILE" and _im.filepath:
                            if not Path(bpy.path.abspath(_im.filepath)).is_file():
                                bpy.data.images.remove(_im)
                    try:
                        bpy.ops.file.pack_all()
                    except RuntimeError:
                        pass
                target = (out_arg if (out_arg.suffix.lower() == f".{f_one}" and fmt != "all") else (out_dir / f"{mat_id}.{f_one}"))
                if f_one == "fbx":
                    bpy.ops.export_scene.fbx(
                        filepath=str(target),
                        use_selection=True,
                        path_mode="COPY",
                        embed_textures=True,
                        mesh_smooth_type="FACE",
                        add_leaf_bones=False,
                    )
                elif f_one == "glb":
                    bpy.ops.export_scene.gltf(
                        filepath=str(target),
                        use_selection=True,
                        export_format="GLB",
                        export_texcoords=True,
                        export_normals=True,
                        export_materials="EXPORT",
                        export_apply=True,
                    )
                elif f_one == "obj":
                    if out_arg.suffix.lower() == ".obj" and fmt != "all":
                        obj_sub = out_arg.parent
                        obj_sub.mkdir(parents=True, exist_ok=True)
                        target = out_arg
                        mtl_path = obj_sub / (out_arg.stem + ".mtl")
                    else:
                        obj_sub = out_dir / f"{mat_id}_obj"
                        obj_sub.mkdir(parents=True, exist_ok=True)
                        target = obj_sub / f"{mat_id}.obj"
                        mtl_path = obj_sub / f"{mat_id}.mtl"
                    bpy.ops.wm.obj_export(
                        filepath=str(target),
                        export_selected_objects=True,
                        export_materials=True,
                        export_uv=True,
                        export_normals=True,
                        path_mode="RELATIVE",
                    )
                    # Copy real source PBR textures right beside .obj and ensure clean relative .mtl links
                    extra_lines = []
                    copy_pairs = []
                    if rgba_file and rgba_file.is_file():
                        copy_pairs.append(("map_Kd", rgba_file))
                    elif bc_file:
                        copy_pairs.append(("map_Kd", bc_file))
                    if rg_file:
                        copy_pairs.append(("map_Pr", rg_file))
                    if nm_file:
                        copy_pairs.append(("map_Bump", nm_file))
                    if op_gray_file and op_gray_file.is_file():
                        copy_pairs.append(("map_d", op_gray_file))
                    elif op_file:
                        copy_pairs.append(("map_d", op_file))
                    for mtl_key, sf in copy_pairs:
                        df = obj_sub / sf.name
                        if sf.resolve() != df.resolve():
                            shutil.copy2(sf, df)
                        extra_lines.append(f"{mtl_key} {sf.name}")
                    if mtl_path.exists():
                        raw_lines = mtl_path.read_text(encoding="utf-8", errors="ignore").splitlines()
                        clean_lines = []
                        seen_keys = set()
                        key_override = {l.split()[0]: l for l in extra_lines}
                        for raw in raw_lines:
                            s = raw.strip()
                            if s.startswith("map_"):
                                parts = s.split(None, 1)
                                if len(parts) == 2:
                                    key = parts[0]
                                    if key in key_override:
                                        clean_lines.append(key_override[key])
                                    else:
                                        fname = Path(parts[1].replace("\\", "/")).name
                                        clean_lines.append(f"{key} {fname}")
                                    seen_keys.add(key)
                                    continue
                            if s or (clean_lines and clean_lines[-1] != ""):
                                clean_lines.append(raw)
                        for l in extra_lines:
                            k = l.split()[0]
                            if k not in seen_keys:
                                clean_lines.append(l)
                                seen_keys.add(k)
                        mtl_path.write_text("\n".join(clean_lines).rstrip() + "\n", encoding="utf-8")
                results.append({"format": f_one, "output": str(target), "bytes": target.stat().st_size if target.exists() else 0})
        finally:
            shutil.rmtree(tmp_dir, ignore_errors=True)
        print(json.dumps({"ok": True, "material": mat_id, "custom_obj": bool(custom_obj), "tex_dir": tex_dir_arg, "alpha_red_only": alpha_is_red_only, "auto_generated_tex": auto_generated_tex, "exports": results}))
        return

    if cmd == "sync-textures":
        import numpy as np
        mat_id = get_arg(args, "--material").lower()
        out_dir = Path(get_arg(args, "--output"))
        out_dir.mkdir(parents=True, exist_ok=True)
        bc_override = get_arg(args, "--basecolor", "")
        bri = float(get_arg(args, "--brightness", "0.0")) / 100.0
        con = float(get_arg(args, "--contrast", "0.0")) / 100.0
        sat = float(get_arg(args, "--saturation", "0.0")) / 100.0
        hue = float(get_arg(args, "--hue", "0.0"))
        rg_off = float(get_arg(args, "--roughness-offset", "0.0"))
        nm_str = float(get_arg(args, "--normal-strength", "1.5"))

        minfo = by_id.get(mat_id)
        if not minfo:
            print(json.dumps({"ok": False, "error_code": 4, "error": f"material not found: {mat_id}"}))
            sys.exit(1)
        ch_map = minfo.get("channels", {})
        mdir = Path(mroot) / minfo.get("rel_path", f"Materials/{mat_id}")

        def load_raw(fp):
            im = bpy.data.images.load(str(fp), check_existing=False)
            im.colorspace_settings.name = "Non-Color"
            w, h = im.size
            px = np.empty(w * h * 4, dtype=np.float32)
            im.pixels.foreach_get(px)
            bpy.data.images.remove(im)
            return w, h, px.reshape(h, w, 4)

        def save_raw(fp, arr, has_alpha=False):
            h, w, _ = arr.shape
            im = bpy.data.images.new(fp.stem, width=w, height=h, alpha=has_alpha)
            im.colorspace_settings.name = "Non-Color"
            im.pixels.foreach_set(np.clip(arr, 0.0, 1.0).ravel())
            im.filepath_raw = str(fp)
            im.file_format = "PNG"
            im.save()
            bpy.data.images.remove(im)

        def find_ch(*keys):
            for k in keys:
                if k in ch_map:
                    fp = mdir / ch_map[k]["file"]
                    if fp.is_file():
                        return fp
            return None

        bc_fp = find_ch("BaseColor", "Albedo", "Diffuse")
        if not bc_fp:
            print(json.dumps({"ok": False, "error_code": 4, "error": "no BaseColor texture found"}))
            sys.exit(1)
        w, h, orig_bc = load_raw(bc_fp)

        if bc_override and Path(bc_override).is_file():
            ow, oh, ed_bc = load_raw(Path(bc_override))
            if (ow, oh) != (w, h):
                # Resize via Blender image scaling to match source resolution
                im_tmp = bpy.data.images.load(str(bc_override), check_existing=False)
                im_tmp.colorspace_settings.name = "Non-Color"
                im_tmp.scale(w, h)
                px = np.empty(w * h * 4, dtype=np.float32)
                im_tmp.pixels.foreach_get(px)
                bpy.data.images.remove(im_tmp)
                ed_bc = px.reshape(h, w, 4)
        else:
            rgb = orig_bc[:, :, :3].copy()
            # Brightness + Contrast
            c_fac = (1.0 + con) if con >= 0 else max(0.05, 1.0 + con)
            rgb = (rgb - 0.5) * c_fac + 0.5 + bri
            # Saturation
            lum = (0.2126 * rgb[:, :, 0] + 0.7152 * rgb[:, :, 1] + 0.0722 * rgb[:, :, 2])[:, :, None]
            rgb = lum + (rgb - lum) * max(0.0, 1.0 + sat)
            # Hue shift (YIQ rotation)
            if abs(hue) > 0.01:
                rad = np.deg2rad(hue)
                cs, sn = np.cos(rad), np.sin(rad)
                r, g, b = rgb[:, :, 0], rgb[:, :, 1], rgb[:, :, 2]
                y = 0.299 * r + 0.587 * g + 0.114 * b
                i = 0.596 * r - 0.274 * g - 0.322 * b
                q = 0.211 * r - 0.523 * g + 0.312 * b
                ni = i * cs - q * sn
                nq = i * sn + q * cs
                rgb[:, :, 0] = y + 0.956 * ni + 0.621 * nq
                rgb[:, :, 1] = y - 0.272 * ni - 0.647 * nq
                rgb[:, :, 2] = y - 1.106 * ni + 1.703 * nq
            ed_bc = orig_bc.copy()
            ed_bc[:, :, :3] = np.clip(rgb, 0.0, 1.0)

        out_bc = out_dir / f"{mat_id}_BaseColor.png"
        save_raw(out_bc, ed_bc, False)
        generated = {"BaseColor": str(out_bc)}

        # Compute luminance delta driving Height, Normal, Roughness, AO sync
        orig_l = 0.2126 * orig_bc[:, :, 0] + 0.7152 * orig_bc[:, :, 1] + 0.0722 * orig_bc[:, :, 2]
        edit_l = 0.2126 * ed_bc[:, :, 0] + 0.7152 * ed_bc[:, :, 1] + 0.0722 * ed_bc[:, :, 2]
        delta_l = edit_l - orig_l

        # Height / Bump
        ht_fp = find_ch("Height", "Displacement", "Bump")
        if ht_fp:
            _, _, ht = load_raw(ht_fp)
            if ht.shape[:2] == (h, w):
                hv = np.clip(ht[:, :, 0] + delta_l * 0.75, 0.0, 1.0)
            else:
                hv = np.clip(edit_l, 0.0, 1.0)
        else:
            hv = np.clip(edit_l, 0.0, 1.0)
        ht_out = np.dstack([hv, hv, hv, np.ones_like(hv)])
        out_ht = out_dir / f"{mat_id}_Height.png"
        save_raw(out_ht, ht_out, False)
        generated["Height"] = str(out_ht)

        # Normal (OpenGL +Y up): blend Sobel gradient of delta_l onto original Normal
        gy = (np.roll(delta_l, -1, axis=0) - np.roll(delta_l, 1, axis=0)) * (nm_str * 1.5)
        gx = (np.roll(delta_l, -1, axis=1) - np.roll(delta_l, 1, axis=1)) * (nm_str * 1.5)
        nm_fp = find_ch("Normal_OpenGL", "Normal_DirectX")
        if nm_fp:
            _, _, orig_nm = load_raw(nm_fp)
            if orig_nm.shape[:2] == (h, w):
                nx = orig_nm[:, :, 0] * 2.0 - 1.0
                ny = orig_nm[:, :, 1] * 2.0 - 1.0
                nz = orig_nm[:, :, 2] * 2.0 - 1.0
            else:
                nx = np.zeros_like(delta_l); ny = np.zeros_like(delta_l); nz = np.ones_like(delta_l)
        else:
            nx = np.zeros_like(delta_l); ny = np.zeros_like(delta_l); nz = np.ones_like(delta_l)
        nx = nx - gx
        ny = ny + gy
        nl = np.sqrt(nx * nx + ny * ny + nz * nz) + 1e-6
        nm_out = np.dstack([(nx / nl) * 0.5 + 0.5, (ny / nl) * 0.5 + 0.5, (nz / nl) * 0.5 + 0.5, np.ones_like(delta_l)])
        out_nm = out_dir / f"{mat_id}_Normal.png"
        save_raw(out_nm, nm_out, False)
        generated["Normal"] = str(out_nm)

        # Roughness
        rg_fp = find_ch("Roughness")
        if rg_fp:
            _, _, rg = load_raw(rg_fp)
            if rg.shape[:2] == (h, w):
                rv = np.clip(rg[:, :, 0] + rg_off - delta_l * 0.25, 0.04, 1.0)
            else:
                rv = np.clip(0.55 + rg_off - delta_l * 0.25, 0.04, 1.0)
        else:
            rv = np.clip(0.55 + rg_off - delta_l * 0.25, 0.04, 1.0)
        rg_out = np.dstack([rv, rv, rv, np.ones_like(rv)])
        out_rg = out_dir / f"{mat_id}_Roughness.png"
        save_raw(out_rg, rg_out, False)
        generated["Roughness"] = str(out_rg)

        # AO
        ao_fp = find_ch("AmbientOcclusion")
        if ao_fp:
            _, _, ao = load_raw(ao_fp)
            if ao.shape[:2] == (h, w):
                av = np.clip(ao[:, :, 0] * np.clip(1.0 + delta_l * 0.35, 0.5, 1.25), 0.0, 1.0)
            else:
                av = np.clip(0.9 + delta_l * 0.35, 0.2, 1.0)
        else:
            av = np.clip(0.9 + delta_l * 0.35, 0.2, 1.0)
        ao_out = np.dstack([av, av, av, np.ones_like(av)])
        out_ao = out_dir / f"{mat_id}_AO.png"
        save_raw(out_ao, ao_out, False)
        generated["AO"] = str(out_ao)

        # Opacity / Alpha (handling red-channel-only masks!)
        op_fp = find_ch("Alpha", "Opacity")
        if op_fp:
            _, _, op = load_raw(op_fp)
            if op.shape[:2] == (h, w):
                rm, gm, bm = float(op[:, :, 0].mean()), float(op[:, :, 1].mean()), float(op[:, :, 2].mean())
                ac = op[:, :, 0] if (rm > 0.01 and gm < rm * 0.25 and bm < rm * 0.25) else (0.2126 * op[:, :, 0] + 0.7152 * op[:, :, 1] + 0.0722 * op[:, :, 2])
                ac = np.clip(ac, 0.0, 1.0)
                op_out = np.dstack([ac, ac, ac, np.ones_like(ac)])
                out_op = out_dir / f"{mat_id}_Opacity_Mask.png"
                save_raw(out_op, op_out, False)
                generated["Opacity_Mask"] = str(out_op)
                rgba = ed_bc.copy()
                rgba[:, :, 3] = ac
                out_rgba = out_dir / f"{mat_id}_BaseColor_RGBA.png"
                save_raw(out_rgba, rgba, True)
                generated["BaseColor_RGBA"] = str(out_rgba)

        manifest = {"material": mat_id, "width": w, "height": h, "generated": generated}
        (out_dir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        print(json.dumps({"ok": True, **manifest}))
        return

    print(json.dumps({"ok": False, "error": f"unknown headless cmd: {cmd}"}))
    sys.exit(1)


if __name__ == "__main__":
    main()
