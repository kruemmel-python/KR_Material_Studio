bl_info = {
    "name": "KR Material Bridge",
    "author": "KR Material Studio v2.0.0",
    "version": (2, 0, 0),
    "blender": (4, 0, 0),
    "location": "View3D > Sidebar > KR Material",
    "description": "Authenticated local loopback bridge between KR Material Studio and Blender (no arbitrary remote execution).",
    "category": "Material",
}

import bpy
import json
import os
import queue
import secrets
import socket
import threading
from pathlib import Path

_DEFAULT_ROOT = Path(r"H:\KR_Flugstudio\KR_Material_Viewer")
_CMD_QUEUE = queue.Queue()
_SERVER = None
_THREAD = None
_TOKEN = ""
_PORT = 0
_INSTANCE_ID = ""


def _registry_path():
    return _DEFAULT_ROOT / "data" / "settings" / "blender_bridges.json"


def _build_pbr_material(mat_info, materials_root):
    name = mat_info.get("display_name") or mat_info.get("folder") or mat_info.get("id") or "KR_Material"
    rel_path = mat_info.get("rel_path") or f"Materials/{mat_info.get('folder', '')}"
    mat_dir = Path(materials_root) / rel_path
    channels = mat_info.get("channels") or {}

    mat = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    nt = mat.node_tree
    nt.nodes.clear()
    out_n = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Metallic"].default_value = 0.0
    nt.links.new(bsdf.outputs["BSDF"], out_n.inputs["Surface"])

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

    def load_tex(ch_name, cs):
        cinfo = channels.get(ch_name)
        if not cinfo:
            return None
        fp = mat_dir / cinfo["file"]
        if not fp.is_file():
            return None
        img = bpy.data.images.load(str(fp), check_existing=True)
        img.colorspace_settings.name = cs
        tex = nt.nodes.new("ShaderNodeTexImage")
        tex.image = img
        nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
        return tex

    bc = load_tex("BaseColor", "sRGB") or load_tex("Albedo", "sRGB") or load_tex("Diffuse", "sRGB")
    ao = load_tex("AmbientOcclusion", "Non-Color")
    if bc and ao:
        mix = nt.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.blend_type = "MULTIPLY"
        mix.inputs["Factor"].default_value = 0.35
        nt.links.new(bc.outputs["Color"], mix.inputs[6])
        nt.links.new(ao.outputs["Color"], mix.inputs[7])
        nt.links.new(mix.outputs[2], bsdf.inputs["Base Color"])
    elif bc:
        nt.links.new(bc.outputs["Color"], bsdf.inputs["Base Color"])

    rg = load_tex("Roughness", "Non-Color")
    gl = load_tex("Glossiness", "Non-Color")
    if rg:
        nt.links.new(rg.outputs["Color"], bsdf.inputs["Roughness"])
    elif gl:
        inv = nt.nodes.new("ShaderNodeInvert")
        nt.links.new(gl.outputs["Color"], inv.inputs["Color"])
        nt.links.new(inv.outputs["Color"], bsdf.inputs["Roughness"])

    mt = load_tex("Metallic", "Non-Color")
    if mt:
        nt.links.new(mt.outputs["Color"], bsdf.inputs["Metallic"])

    em = load_tex("Emission", "sRGB")
    if em and "Emission Color" in bsdf.inputs:
        nt.links.new(em.outputs["Color"], bsdf.inputs["Emission Color"])
        if "Emission Strength" in bsdf.inputs:
            bsdf.inputs["Emission Strength"].default_value = 1.0

    # Normal Map + Bump combined properly (never overwrite BSDF Normal socket!)
    norm_out = None
    ngl = load_tex("Normal_OpenGL", "Non-Color")
    ndx = load_tex("Normal_DirectX", "Non-Color")
    if ngl:
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nt.links.new(ngl.outputs["Color"], nm.inputs["Color"])
        norm_out = nm.outputs["Normal"]
    elif ndx:
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        inv = nt.nodes.new("ShaderNodeInvert")
        cmb = nt.nodes.new("ShaderNodeCombineColor")
        nt.links.new(ndx.outputs["Color"], sep.inputs["Color"])
        nt.links.new(sep.outputs["Green"], inv.inputs["Color"])
        nt.links.new(sep.outputs["Red"], cmb.inputs["Red"])
        nt.links.new(inv.outputs["Color"], cmb.inputs["Green"])
        nt.links.new(sep.outputs["Blue"], cmb.inputs["Blue"])
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nt.links.new(cmb.outputs["Color"], nm.inputs["Color"])
        norm_out = nm.outputs["Normal"]

    ht = load_tex("Height", "Non-Color") or load_tex("Displacement", "Non-Color")
    if ht:
        bmp = nt.nodes.new("ShaderNodeBump")
        bmp.inputs["Strength"].default_value = 0.25
        bmp.inputs["Distance"].default_value = 0.02
        nt.links.new(ht.outputs["Color"], bmp.inputs["Height"])
        if norm_out is not None:
            nt.links.new(norm_out, bmp.inputs["Normal"])
        norm_out = bmp.outputs["Normal"]

    if norm_out is not None:
        nt.links.new(norm_out, bsdf.inputs["Normal"])

    al = load_tex("Alpha", "Non-Color")
    if al and al.image:
        is_red_mask = False
        try:
            import numpy as _np
            w, h = al.image.size
            if w > 0 and h > 0:
                px = _np.empty(w * h * 4, dtype=_np.float32)
                al.image.pixels.foreach_get(px)
                px = px.reshape(h, w, 4)
                rm = float(px[:, :, 0].mean())
                gm = float(px[:, :, 1].mean())
                bm = float(px[:, :, 2].mean())
                is_red_mask = (rm > 0.01 and gm < rm * 0.25 and bm < rm * 0.25)
        except Exception:
            is_red_mask = False
        if is_red_mask:
            sep_a = nt.nodes.new("ShaderNodeSeparateColor")
            nt.links.new(al.outputs["Color"], sep_a.inputs["Color"])
            nt.links.new(sep_a.outputs["Red"], bsdf.inputs["Alpha"])
        else:
            nt.links.new(al.outputs["Color"], bsdf.inputs["Alpha"])
        mat.use_backface_culling = False
        if "Subsurface Weight" in bsdf.inputs:
            bsdf.inputs["Subsurface Weight"].default_value = 0.15

    return mat


def _handle_command(req):
    cmd = req.get("cmd", "")
    sc = bpy.context.scene
    if cmd == "status":
        return {"ok": True, "blender_version": bpy.app.version_string, "scene": sc.name, "instance_id": _INSTANCE_ID, "port": _PORT}
    if cmd == "scenes":
        return {"ok": True, "scenes": [s.name for s in bpy.data.scenes]}
    if cmd == "objects":
        objs = [{"name": o.name, "slots": len(o.material_slots), "has_uv": bool(o.data.uv_layers)} for o in sc.objects if o.type == "MESH"]
        return {"ok": True, "objects": objs}
    if cmd == "selected":
        objs = [o.name for o in bpy.context.selected_objects if o.type == "MESH"]
        return {"ok": True, "selected": objs}
    if cmd == "materials":
        return {"ok": True, "materials": [m.name for m in bpy.data.materials]}
    if cmd == "slots":
        o = bpy.data.objects.get(req.get("object", ""))
        if not o or o.type != "MESH":
            return {"ok": False, "error_code": 4, "error": f"mesh object not found: {req.get('object')}"}
        slots = [{"index": i, "material": sl.material.name if sl.material else None} for i, sl in enumerate(o.material_slots)]
        return {"ok": True, "object": o.name, "slots": slots}
    if cmd == "undo":
        bpy.ops.ed.undo()
        return {"ok": True, "undone": True}
    if cmd == "apply":
        mat_info = req.get("material", {})
        mroot = req.get("materials_root", str(_DEFAULT_ROOT))
        slot = int(req.get("slot", 0))
        dry = bool(req.get("dry_run", False))
        targets = []
        if req.get("selected"):
            targets = [o for o in bpy.context.selected_objects if o.type == "MESH"]
        else:
            for oname in req.get("objects", []):
                o = bpy.data.objects.get(oname.strip())
                if not o or o.type != "MESH":
                    return {"ok": False, "error_code": 4, "error": f"mesh object not found: {oname}"}
                targets.append(o)
        if not targets:
            return {"ok": False, "error_code": 4, "error": "no target mesh objects"}
        missing_uv = [o.name for o in targets if not o.data.uv_layers]
        if dry:
            return {"ok": True, "dry_run": True, "targets": [o.name for o in targets], "missing_uv": missing_uv}
        bpy.ops.ed.undo_push(message="KR Material Apply")
        mat = _build_pbr_material(mat_info, mroot)
        applied = []
        for o in targets:
            while len(o.material_slots) <= slot:
                o.data.materials.append(None)
            o.material_slots[slot].material = mat
            applied.append(o.name)
        return {"ok": True, "material": mat.name, "slot": slot, "applied": applied, "missing_uv": missing_uv}
    if cmd == "apply_batch":
        dbp = Path(req.get("db", str(_DEFAULT_ROOT / "data" / "material_index" / "materials_db.json")))
        mroot = req.get("materials_root", str(_DEFAULT_ROOT))
        db = json.loads(dbp.read_text(encoding="utf-8"))
        by_id = {m["id"].lower(): m for m in db.get("materials", [])}
        items = req.get("assignments", [])
        # Pre-validate
        for it in items:
            if not bpy.data.objects.get(it["object"]):
                return {"ok": False, "error_code": 4, "error": f"missing object: {it['object']}"}
            if it["material"].lower() not in by_id:
                return {"ok": False, "error_code": 4, "error": f"missing material: {it['material']}"}
        if req.get("dry_run"):
            return {"ok": True, "dry_run": True, "validated": len(items)}
        bpy.ops.ed.undo_push(message="KR Material Batch")
        done = []
        for it in items:
            o = bpy.data.objects[it["object"]]
            mat = _build_pbr_material(by_id[it["material"].lower()], mroot)
            slot = int(it.get("slot", 0))
            while len(o.material_slots) <= slot:
                o.data.materials.append(None)
            o.material_slots[slot].material = mat
            done.append({"object": o.name, "material": mat.name, "slot": slot})
        return {"ok": True, "applied_count": len(done), "results": done}
    return {"ok": False, "error_code": 1, "error": f"unknown bridge command: {cmd}"}


def _pump_queue():
    while not _CMD_QUEUE.empty():
        req, holder, ev = _CMD_QUEUE.get()
        try:
            holder["resp"] = _handle_command(req)
        except Exception as e:
            holder["resp"] = {"ok": False, "error_code": 7, "error": str(e)}
        finally:
            ev.set()
    return 0.05


def _register_bridge():
    rp = _registry_path()
    rp.parent.mkdir(parents=True, exist_ok=True)
    items = []
    if rp.exists():
        try:
            items = json.loads(rp.read_text(encoding="utf-8"))
        except Exception:
            items = []
    items = [x for x in items if x.get("pid") != os.getpid()]
    items.append({
        "instance_id": _INSTANCE_ID,
        "pid": os.getpid(),
        "port": _PORT,
        "token": _TOKEN,
        "blender_version": bpy.app.version_string,
        "scene": bpy.context.scene.name,
    })
    rp.write_text(json.dumps(items, indent=2), encoding="utf-8")


def _server_loop():
    while True:
        try:
            conn, _ = _SERVER.accept()
        except OSError:
            break
        with conn:
            try:
                data = conn.recv(1024 * 1024).decode("utf-8", errors="replace").strip()
                req = json.loads(data)
                if req.get("token") != _TOKEN:
                    conn.sendall(b'{"ok":false,"error_code":6,"error":"unauthorized"}\n')
                    continue
                holder = {}
                ev = threading.Event()
                _CMD_QUEUE.put((req, holder, ev))
                if not ev.wait(timeout=30.0):
                    conn.sendall(b'{"ok":false,"error_code":7,"error":"timeout"}\n')
                    continue
                conn.sendall((json.dumps(holder["resp"]) + "\n").encode("utf-8"))
            except Exception as e:
                conn.sendall((json.dumps({"ok": False, "error_code": 7, "error": str(e)}) + "\n").encode("utf-8"))


def register():
    global _SERVER, _THREAD, _TOKEN, _PORT, _INSTANCE_ID
    _TOKEN = secrets.token_hex(16)
    _INSTANCE_ID = f"blender-{os.getpid()}"
    _SERVER = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    _SERVER.bind(("127.0.0.1", 0))
    _PORT = _SERVER.getsockname()[1]
    _SERVER.listen(4)
    _THREAD = threading.Thread(target=_server_loop, daemon=True)
    _THREAD.start()
    bpy.app.timers.register(_pump_queue, persistent=True)
    _register_bridge()


def unregister():
    global _SERVER
    if _SERVER:
        try:
            _SERVER.close()
        except Exception:
            pass
        _SERVER = None
    if bpy.app.timers.is_registered(_pump_queue):
        bpy.app.timers.unregister(_pump_queue)
