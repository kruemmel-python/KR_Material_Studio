# KR Mesh Plugin Rules

When `/kr-mesh` is active:
1. Use `H:\KR_Flugstudio\V_2\KR_BUILD\kr-material.exe` (or the `kr-mesh` MCP tools) — never the older `KR_Material_Viewer` binary.
2. Treat `H:\KR_Flugstudio\KR_Material_Viewer\Materials\`, `H:\KR-Garment-Studio\`, and `H:\KR-Garment-Studio-objekts\` as strictly read-only source libraries.
3. Verify material IDs, mesh IDs, object names, and slots before applying or exporting. Never invent identifiers.
4. For multi-material edits on a single mesh (e.g. roof wood vs. wall wood on `WikingerLanghaus`), use `kr_blender_assign_region` / `kr-material.exe blender assign-region`.
5. Inspect rendered preview PNGs and actual exit codes/JSON results before claiming success.
