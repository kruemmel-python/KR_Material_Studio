---
name: kr-mesh
description: Steuert das lokale KR Material Studio V_2 (952 Meshes, PBR-Materialbibliothek, 3D-Mesh-/Textur-Editor, Blender-Bridge, CLI assign-region, Fit & Rig Studio und 38 MCP-Tools) über H:\KR_Flugstudio\V_2\KR_BUILD\kr-material.exe.
---

# KR Mesh & Material Studio V_2 (`/kr-mesh`)

Nutze dieses Plugin, um lokal unter Windows 11 x64 mit **KR Material Studio V_2** 3D-Meshes zu erzeugen, PBR-Texturen zu suchen/synchronisieren, Regionen (z. B. Dach vs. Hauswände) getrennt zu materialisieren, Meshes anzupassen/zu riggen und direkt in Blender 5.3.1 zu arbeiten.

- **CLI-Pfad:** `H:\KR_Flugstudio\V_2\KR_BUILD\kr-material.exe`
- **GUI-Pfad:** `H:\KR_Flugstudio\V_2\KR_BUILD\KR_Material_Studio.exe`
- **MCP-Server:** `kr-mesh` (38 Tools via `mcp serve` über stdio)
- **Originalquellen (nur lesen, niemals verändern):**
  - `H:\KR_Flugstudio\KR_Material_Viewer\Materials\` (PBR-Bibliothek)
  - `H:\KR-Garment-Studio\` (`300` Astrid- + `300` Eirik-Schnitte, `174` Outfits-2.0)
  - `H:\KR-Garment-Studio-objekts\` (`100` Assets, `69` Szenen-Objekte, `30` 2K-PBR-Materialien)

---

## Standard-Workflow

1. **System prüfen:** `kr_material_doctor` bzw. `kr-material.exe doctor`.
2. **Materialien & Meshes finden:**
   - PBR-Texturen: `kr_material_search` (z. B. `query: "dunkle Baumrinde"`, `resolution: 2048`, `alpha: true`), danach `kr_material_inspect` / `kr_material_validate`.
   - Mesh-Katalog (**952 Meshes**): `kr_engine_list` (`source: "all|garment|factory|viking|outfits|scenes"`, optional `search`).
3. **3D-Objekte erzeugen:**
   - Architektur/Props/Objekte (`100` Assets): `kr_engine_generate_viking` / `engine generate-viking --item <id> [--material <m>] [--secondary-material <m2>] [--length L] [--width W] [--height H] [--ornament F] [--wear F] [--texture-resolution 512|1024|2048|4096] [--detail 1|2|3] [--seed N] [--output <dir>]`.
   - Kleidung (`300` Schnitte): `kr_engine_generate_garment` / `engine generate-garment --item <id> [--fit tight|regular|relaxed|oversized] [--lod 0|1|2] [--output <dir>]`.
4. **Materialien & Regionen zuweisen (Blender Live-Bridge oder Headless):**
   - Ganze Objekte/Slots: `kr_blender_apply_material`, `kr_blender_apply_batch`.
   - **Geometrische Regionen (z. B. Dach ≠ Hauswände):** `kr_blender_assign_region` / `blender assign-region`:
     - Eingabe: `--blend <in.blend>` **oder** `--input <file.obj|.glb|.gltf|.fbx>`
     - Filter (kombinierbar): `--object <name>`, `--source-slot <N>`, `--source-slot-name <s>`, `--min-z` / `--max-z`, `--min-z-rel` / `--max-z-rel` (`0..1`), `--normal-up-min` / `--normal-up-max`, `--normal-abs-z-max`, `--world`
     - Regeln-Batch: `--rules <rules.json>`
     - Materialien: aus der **KR-Materialdatenbank** (`Materials\`) **oder** aus `H:\KR-Garment-Studio-objekts\Material\` (`aged_oak`, `nordic_pine`, `charred_wood`, `river_stone`, `forged_iron`, …) **oder** `--tex-dir <dir>`
     - Ausgaben: `--output <out.blend>`, `--export-obj`, `--export-glb`, `--export-fbx`, `--render <preview.png>`
5. **Textur-Sync & Export:**
   - `kr_texture_sync`: `BaseColor` bearbeiten und `Normal`, `Height`, `Roughness`, `AO`, `Opacity_Mask` automatisch ableiten.
   - `kr_blender_export_mesh` / `kr_blender_export_custom_mesh` / `kr_blender_export_asset` / `kr_blender_export_library`.
6. **Universelles Fit & Rig Studio:**
   - `kr_fit_surface` (`BVHTree` Oberflächen-Anpassung mit Mindestabstand)
   - `kr_fit_contact` (starre Schalen/Rüstungen/Verkleidungen)
   - `kr_fit_physics` (Blender-Cloth- & Kollisionssimulation)
   - `kr_fit_rig_transfer` (Armature + normierte baryzentrische Skinning-Gewichte)
7. **Ergebnis prüfen:** Vor jeder Erfolgsmeldung tatsächliche Dateien, Polygon-/Slot-Zahlen und – bei visuellen Aufgaben – das gerenderte Vorschaubild prüfen.

---

## Rezept-Beispiel: Langhaus mit **zwei unterschiedlichen Holzsorten**

```powershell
# 1) Langhaus erzeugen (Eichen-Rahmen, Kiefern-Wände, Flussstein, Eisen)
H:\KR_Flugstudio\V_2\KR_BUILD\kr-material.exe engine generate-viking `
  --item WikingerLanghaus --material aged_oak --secondary-material nordic_pine `
  --length 12.0 --width 5.6 --height 4.4 --detail 2 --seed 42 `
  --output H:\KR_Flugstudio\V_2\test_output\langhaus

# 2) Dach-Region (min_z_rel 0.40, geneigte Normale) mit charred_wood belegen
#    (Wände & vertikale Giebel bleiben nordic_pine, Pfosten bleiben aged_oak!)
H:\KR_Flugstudio\V_2\KR_BUILD\kr-material.exe blender assign-region `
  --input H:\KR_Flugstudio\V_2\test_output\langhaus\WikingerLanghaus.glb `
  --rules langhaus_rules.json `
  --output H:\KR_Flugstudio\V_2\test_output\langhaus\WikingerLanghaus_2Hoelzer.blend `
  --export-glb H:\KR_Flugstudio\V_2\test_output\langhaus\WikingerLanghaus_2Hoelzer.glb `
  --export-obj H:\KR_Flugstudio\V_2\test_output\langhaus\WikingerLanghaus_2Hoelzer.obj `
  --render H:\KR_Flugstudio\V_2\test_output\langhaus\WikingerLanghaus_2Hoelzer.png
```

## Verbindliche Regeln
- Erfinde niemals Material-IDs, Mesh-Namen oder Blender-Objekte – frage sie immer zuerst über MCP/CLI ab.
- Verändere niemals Dateien in `Materials\`, `H:\KR-Garment-Studio\` oder `H:\KR-Garment-Studio-objekts\`.
- Schreibe alle Exporte und Testausgaben unter `H:\KR_Flugstudio\V_2\test_output\` oder einen vom Nutzer genannten Zielpfad auf `H:\`.
- Melde keine visuelle Korrektheit ohne tatsächliche Prüfung des gerenderten Bildes.
