<div align="center">

# KR Material Studio `V_2`

**Native Windows 11 x64 PBR Material Library, 3D Mesh Engine, Sculpt & Texture Editors, Universal Fit/Rig Studio & AI-Agent MCP Server**

[![Platform](https://img.shields.io/badge/Platform-Windows%2011%20x64-0078D6?style=for-the-badge&logo=windows)](https://github.com/kruemmel-python/KR_Material_Studio)
[![Languages](https://img.shields.io/badge/Core-C%2B%2B20%20%7C%20Rust%20%7C%20Go-orange?style=for-the-badge)](dokumentation.md)
[![Blender](https://img.shields.io/badge/Blender-5.3.1%20Integration-E87D0D?style=for-the-badge&logo=blender)](BLENDER_INTEGRATION.md)
[![MCP](https://img.shields.io/badge/MCP%20Server-38%20Tools-2EA44F?style=for-the-badge)](MCP_REFERENCE.md)
[![Offline](https://img.shields.io/badge/100%25%20Offline-No%20Electron%20%7C%20No%20Cloud-1f6feb?style=for-the-badge)](README.md)

</div>

---

## Überblick

**KR Material Studio `V_2`** ist eine vollständig native, hardwarebeschleunigte **Windows-11-x64-Anwendung** ohne Electron, WebView, Node.js oder Cloud-Abhängigkeiten. Sie vereint **C++20 / OpenGL** (GUI, PBR-Renderer, Echtzeit-Editoren, prozedurale Mesh-Engine), **Rust** (datenbank- und dateisystemnahe Kernbibliothek über stabile C-ABI v2), **Go** (CLI & lokaler JSON-RPC-2.0-MCP-Server) sowie **Blender 5.3.1** (Live-Bridge & Headless-Export/Fit/Rig-Backend).

### Kernfunktionen

- **Hardwarebeschleunigte PBR-Materialbibliothek**
  - GLSL Cook-Torrance/GGX-Renderer (Smith-GGX, Fresnel-Schlick, Normal-Mapping OpenGL/DirectX, Roughness/Glossiness, Metallic, AO, Height, Alpha-Cutout/Blending)
  - Speicherbegrenzter **LRU-VRAM-Cache** + **WIC-Decoding** (verhindert VRAM-Überlauf bei großen 4K-Bibliotheken)
  - **Auto-Sync**: erkennt neu hinzugefügte und gelöschte Materialordner automatisch im laufenden Betrieb
  - **14pt `Segoe UI`**-Oberfläche mit vollständig **Vollbild-responsivem** Layout (`4` → `6+` Spalten)
- **Nativer 3D-Mesh-Editor** (`src/cpp/kr_mesh_editor.hpp`)
  - Sculpt-Pinsel (`Grab / Ziehen`, `Inflate / Aufblasen`, `Smooth / Glätten`), globale Deformer (`Twist`, `Bend`, `Taper`, `Noise`, `Scale X/Y/Z`), `Übernehmen`, `Undo` (20 Schritte), `Reset`, `Drahtgitter`
  - **Direkte Texturzuweisung aus der Material-Datenbank** (`Zuweisen` = Live-Vorschau im Editor, `Übernehmen` = isolierte Rückspeicherung **nur** auf das jeweilige Mesh in der Mesh-Engine)
  - Echter Export als **`.fbx`**, **`.glb`** und **`.obj`** mit eingebetteten bzw. relativ verlinkten Texturen (inkl. automatischem Fix für Quixel-Rot-Kanal-`Opacity`-Masken → `alphaMode: "MASK"`)
- **Nativer PBR-Textur-Editor mit automatischem Map-Sync** (`src/cpp/kr_texture_editor.hpp`)
  - Pinsel (`Farbe`, `Dodge`, `Burn`, `Original/Radierer`) + Slider (`Helligkeit`, `Kontrast`, `Sättigung`, `Farbton`, `Relief-Stärke`, `Rauheits-Versatz`)
  - Berechnet beim Speichern automatisch **`Normal`**, **`Height`**, **`Roughness`**, **`AO`**, **`Opacity_Mask`** und **`BaseColor_RGBA`** aus der Luminanzdifferenz ΔL und aktualisiert das offene 3D-Mesh **live**
- **Integrierte prozedurale Mesh-Engine** (`src/cpp/kr_mesh_engine.hpp`) — **952 Meshes**
  - **9 eigene C++20-Grundformen** in Echtzeit (`0 ms`): `Kugel`, `Würfel`, `Zylinder`, `Kegel`, `Torus`, `Terrain/Hügel`, `Felsen/Boulder`, `Pflanzen-Büschel`, `Gefäß`
  - **`KR-Garment-Studio` Astrid (300)** & **Eirik (300)** via `cuts.tsv` + vorkompilierte `Factory-2.0` `.obj` (sofort ladbar inkl. echter 2K-Stofftexturen)
  - **`KR-Garment-Studio-objekts` (100)** via `viking_catalog.json` + vorkompilierte `assets_100` `.obj` (inkl. 30 PBR-Materialien)
  - **Fertige `Outfits-2.0` (174)** & **Szenen-Objekte (69)** (`.glb` → `.obj` + automatische Textur-Extraktion beim ersten Laden)
  - **Automatische Textur-Erzeugung (Fallback)**: fehlen bei einem Mesh reale Texturen, erzeugt die Engine bzw. der Exporter automatisch nahtlose prozedurale PBR-Maps (`BaseColor`, `Normal`, `Roughness`, `Height`, `AO`)
  - **CLI-Regions-Zuweisung (`blender assign-region`)**: beliebige `.blend`/`.obj`/`.glb`/`.fbx`-Meshes nach Höhe (`Z` / `Z_rel`), Normale und Quellslot auftrennen und getrennt mit KR-DB- oder Viking-PBR-Materialien belegen (z. B. Langhaus-Dach ≠ Hauswände)
- **Universelles Fit- & Rig-Studio** (`blender/kr_fit_engine.py`, `src/cpp/kr_fit_studio.hpp`) — nicht auf Kleidung beschränkt:
  - **Surface Fit**: beliebige Meshes per `BVHTree` + Laplacian-Glättung mit Mindestabstand an Zieloberflächen anpassen
  - **Contact Fit**: starre Schalen/Rüstungen/Verkleidungen/Abdeckungen (`offset`, `thickness`, `bevel`, Regionen `all|top|front|back|band`)
  - **Physikalische Anpassung**: echte Blender-Cloth- & Collision-Simulation über beliebige Kollisionskörper
  - **Rig Transfer**: Armature + normierte baryzentrische Skinning-Gewichte auf beliebige statische Meshes übertragen
- **Nativer Streaming-FBX-Parser & ZIP64-Unterstützung** in reinem Rust (0 externe Crates)
- **Blender-5.3.1-Bridge & KI-Agenten-MCP-Server**: authentifizierte lokale Loopback-Bridge (`127.0.0.1`) + **38 MCP-Tools** (`stdio`, JSON-RPC 2.0)

---

## Screenshots

| Hauptansicht (Vollbild, 14pt `Segoe UI`) | 3D-Mesh-Editor (verformt + Herbst-Texturen) |
|---|---|
| ![Hauptansicht](screenshots/v2_main_gui.png) | ![3D-Mesh-Editor](screenshots/mesh_editor_wk1ncbxja_deformed.png) |

| Textur-Editor (`BaseColor` bearbeitbar) | Auto-synchronisierte `Normal`-Map |
|---|---|
| ![Textur-Editor](screenshots/tex_editor_14pt_fullscreen.png) | ![Normal-Sync](screenshots/tex_editor_normal_sync.png) |

| Mesh-Engine (`Terrain / Hügel`) | Mesh-Engine (`Felsen / Boulder`) |
|---|---|
| ![Terrain](screenshots/v2_engine_terrain.png) | ![Boulder](screenshots/v2_engine_rock.png) |

| Echte 2K-Stofftextur im Mesh-Editor | Auto-generierte Fallback-PBR-Textur |
|---|---|
| ![T-Shirt](screenshots/v2_tshirt_textured.png) | ![Auto-Vessel](screenshots/v2_engine_autotex_vessel.png) |

| `Outfits-2.0` (`KR_gerade_jeans` + Denim) | Szenen-Objekte (`01_Wikinger_Langhaus`) |
|---|---|
| ![Outfits](screenshots/v2_eng_src4_outfits.png) | ![Szenen](screenshots/v2_eng_src5_scenes.png) |

### Universelle Fit- & Rig-Engine (Echtläufe in Blender 5.3.1)

| Surface Fit (`0` Durchdringungen) | Contact Fit (starre Schale) |
|---|---|
| ![Surface Fit](screenshots/v2_fit_surface.png) | ![Contact Fit](screenshots/v2_fit_contact.png) |

| Physikalische Anpassung (`Cloth + Collision`) | Rig Transfer (`71` Knochen, `100 %` gewichtet) |
|---|---|
| ![Physics Fit](screenshots/v2_fit_physics.png) | ![Rig Transfer](screenshots/v2_fit_rig_transfer.png) |

---

## Architektur

```mermaid
flowchart TB
    User["Benutzer (Windows 11 x64)"] --> GUI["KR_Material_Studio.exe (C++20 / Win32 / OpenGL)"]
    Agent["KI-Agent (Antigravity / Codex / Gemini)"] --> MCP["kr-material.exe mcp serve (Go JSON-RPC 2.0, 38 Tools)"]
    CLIUser["Terminal / Skripte"] --> CLI["kr-material.exe (Go CLI)"]

    GUI -->|"C-ABI v2"| Rust["kr_mat_core.dll (Pure Rust std)"]
    GUI -->|"CreatePipe"| CLI
    GUI --> ME["3D-Mesh-Editor"]
    GUI --> TE["Textur-Editor (Map-Sync)"]
    GUI --> ENG["Mesh-Engine (952 Meshes: 9 + 300 + 300 + 100 + 174 + 69)"]
    GUI --> FIT["Fit & Rig Studio"]

    CLI -->|"C-ABI v2"| Rust
    MCP --> CLI
    CLI -->|"127.0.0.1 TCP + Token"| Bridge["Blender Addon: KR Material Bridge"]
    CLI -->|"Headless bpy"| HL["kr_headless.py / kr_fit_engine.py"]
```

---

## Schnellstart

### 1. Fertiges Release nutzen
1. Release-ZIP (`KR_Material_Studio_V2_win64.zip`) aus den [GitHub Releases](https://github.com/kruemmel-python/KR_Material_Studio/releases) entpacken.
2. Eigene PBR-Materialordner unter `Materials\` ablegen *(werden beim Start automatisch indiziert; Originaldateien bleiben unverändert)*.
3. `START_KR_MATERIAL_STUDIO.cmd` starten.
4. Optional Blender-Bridge installieren: `INSTALL_BLENDER_BRIDGE.cmd`.

### 2. Aus dem Quellcode bauen (`build.cmd`)
Voraussetzungen: **KR Compiler IDE** (`H:\KR-Compiler\KR-Compiler-Windows-x64-v4.3.1` oder `KR_HOME`), `rustc`, `go`, `g++` (MinGW C++20), optional **Blender 5.3.1** (`H:\Blender\blender.exe`).

```cmd
build.cmd
```

Erzeugt warnungsfrei (`-D warnings` in Rust, `-Wall -Wextra -Werror` in C++20):
- `KR_BUILD\kr_mat_core.dll`
- `KR_BUILD\kr-material.exe`
- `KR_BUILD\KR_Material_Studio.exe`

---

## CLI-Beispiele (`kr-material.exe`)

```cmd
:: Materialbibliothek & Suche
kr-material doctor
kr-material library scan
kr-material search "rauer brauner Naturstein" --resolution 2048

:: Exporte mit eingebetteten Texturen (inkl. Rot-Kanal-Alpha-Fix!)
kr-material blender export-mesh wk1ncbxja --format all --output test_output\mesh_exports
kr-material texture sync wk1ncbxja --brightness 12 --hue 40 --normal-strength 2.2 --output test_output\edited_materials\wk1ncbxja_autumn
kr-material blender export-custom-mesh --material wk1ncbxja --obj deformed.obj --tex-dir test_output\edited_materials\wk1ncbxja_autumn --format glb --output out.glb

:: Mesh-Engine (952 Meshes: 9 Native + 300 Astrid + 300 Eirik + 100 Objekte + 174 Outfits + 69 Szenen)
kr-material engine list --source all
kr-material engine generate-viking --item WikingerLanghaus --material aged_oak --secondary-material nordic_pine --length 12.0 --width 5.6 --height 4.4 --detail 2 --seed 42
kr-material blender assign-region --input WikingerLanghaus.glb --rules langhaus_rules.json --output WikingerLanghaus_2Hoelzer.blend --export-glb WikingerLanghaus_2Hoelzer.glb --render preview.png
kr-material engine generate-garment --item polohemd --fit regular --lod 0

:: Universelles Fit & Rig Studio
kr-material fit surface-fit --target Langhaustisch.obj --source plate.obj --clearance-mm 4 --smooth 3
kr-material fit contact-fit --target Langhaustisch.obj --region top --offset-mm 4 --thickness-mm 12 --bevel-mm 2
kr-material fit physics-fit --target Langhaustisch.obj --source drape_cloth.obj --frames 36 --collision-mm 5
kr-material fit rig-transfer --rig-source polohemd.glb --target t_shirt.obj --max-influences 4 --smooth 2

:: MCP-Server für KI-Agenten (38 Tools über stdio)
kr-material mcp serve
```

Vollständige Referenzen: [CLI_REFERENCE.md](CLI_REFERENCE.md) · [MCP_REFERENCE.md](MCP_REFERENCE.md) · [dokumentation.md](dokumentation.md)

---

## Antigravity-Plugin (`/kr-mesh`) & MCP-Einbindung

Das fertige Antigravity-Plugin liegt unter [`plugins/kr-mesh/`](plugins/kr-mesh/) (`plugin.json`, `mcp_config.json`, `skills/kr-mesh/SKILL.md`, `rules/AGENTS.md`, `README.md`) und bindet **alle 38 MCP-Tools** sowie den Skill **`/kr-mesh`** ein.

**Installation unter Windows:**
```powershell
Copy-Item -Recurse -Force "plugins\kr-mesh" "$env:USERPROFILE\.gemini\config\plugins\kr-mesh"
```
Danach ist das Plugin in Antigravity direkt mit **`/kr-mesh`** aufrufbar (Pfade in `mcp_config.json` ggf. an den eigenen Installationsort anpassen).

Generische MCP-Konfiguration (`plugins/mcp/mcp.json`):

```json
{
  "mcpServers": {
    "kr-material-studio": {
      "command": "H:\\KR_Flugstudio\\V_2\\KR_BUILD\\kr-material.exe",
      "args": ["mcp", "serve"],
      "env": {}
    }
  }
}
```

---

## Dokumentation

- **[dokumentation.md](dokumentation.md)** — vollständige Entwicklerdokumentation (Architektur, C-ABI v2, Codebeispiele, Algorithmen, Erweiterungsleitfaden)
- **[CLI_REFERENCE.md](CLI_REFERENCE.md)** — sämtliche CLI-Befehle & Optionen
- **[MCP_REFERENCE.md](MCP_REFERENCE.md)** — alle 38 MCP-Tools
- **[BLENDER_INTEGRATION.md](BLENDER_INTEGRATION.md)** — Live-Bridge & Headless-Worker
- **[ARCHITECTURE.md](ARCHITECTURE.md)** · **[TEST_REPORT.md](TEST_REPORT.md)** · **[PERFORMANCE_REPORT.md](PERFORMANCE_REPORT.md)**

---

## Hinweise zu Drittmaterialien & Datenschutz

- **Keine Weiterverbreitung proprietärer Texturen:** Der lokale Ordner `Materials\` (z. B. Quixel/Megascans-Bibliotheken), `test_output\`, `cache\` und lokale Bridge-Tokens sind über `.gitignore` ausgeschlossen und nicht Teil dieses Repositories oder Releases.
- **Lokale Pfade:** Die externe Integration (`KR-Garment-Studio`, `KR-Garment-Studio-objekts`, `Blender 5.3.1`) ist optional; die Kern-App, der PBR-Renderer, die 9 prozeduralen Grundformen, der Mesh-Editor, der Textur-Editor und die Rust-Bibliothek funktionieren eigenständig.

---

<div align="center">
Entwickelt von <strong>kruemmel-python</strong> · KR Material Studio V_2
</div>
