---
name: kr-material-studio
description: Search, inspect, validate, preview, extract FBX textures, and apply local PBR materials from H:\KR_Flugstudio\KR_Material_Viewer to Blender meshes via CLI or MCP.
---

# KR Material Studio v2.0.0 Agent Skill

Use the `kr-material-studio` MCP tools or `H:\KR_Flugstudio\KR_Material_Viewer\KR_BUILD\kr-material.exe`.

## Standard Autonomous Workflow
1. Run `kr_material_doctor` (or `kr-material doctor`) to verify core DLL, Materials directory, and Blender bridge status.
2. Search semantically with `kr_material_search` (e.g. `query: "dunkle Baumrinde"`, `resolution: 2048`, `alpha: true`).
3. Inspect candidate metadata with `kr_material_inspect` and `kr_material_validate`. Never invent material IDs.
4. Query Blender instances (`kr_blender_instances`), objects (`kr_blender_list_objects`), and slots (`kr_blender_material_slots`).
5. Apply with `kr_blender_apply_material` or `kr_blender_apply_batch` (live bridge or headless `--blend` / `--output`).
6. Verify the output and report exact material IDs, object names, slots, and file paths.
