# KR Material Studio v2.0.0 — Entwicklerdokumentation

> **Ziel dieser Dokumentation:** Ein Entwickler soll Architektur, Schnittstellen, Datenflüsse, Algorithmen und Erweiterungspunkte des gesamten Projekts vollständig verstehen können, ohne den Quellcode Zeile für Zeile lesen zu müssen.

---

## 1. Projektüberblick

**KR Material Studio v2.0.0** ist eine vollständig native, offline lauffähige **Windows-11-x64-Anwendung** zur Verwaltung, Vorschau, Bearbeitung, Validierung und zum Export lokaler PBR-Materialien und 3D-Pflanzen-/Fels-Meshes.

- **Keine Browser-/WebView-Abhängigkeiten:** kein Electron, kein WebView, kein Node.js, keine Cloud-APIs.
- **Native Mehrsprachen-Architektur:** kombiniert **C++20 / OpenGL** (GUI, PBR-Renderer, 3D-Mesh-Editor, Textur-Editor), **Rust** (Indizierung, Datenbank, Bildmetadaten, ZIP/ZIP64, binärer FBX-Parser, SHA-256) und **Go** (CLI, Blender-Prozessverwaltung, MCP-Server für KI-Agenten).
- **Blender-5.3.1-Integration:** Live-Loopback-Addon (**KR Material Bridge**) sowie Headless-Export/Sync-Pipeline (**`kr_headless.py`**).
- **Bestandsschutz:** Die Originalbibliothek unter `Materials\` wird ausschließlich gelesen. Alle Caches, Datenbanken, bearbeiteten Texturen und Exporte landen strikt getrennt in `data\`, `cache\`, `assets\` und `test_output\`.

### Produzierte Binärartefakte (`KR_BUILD\`)

| Datei | Größe | Rolle |
|---|---:|---|
| `kr_mat_core.dll` | 1.631.312 B | Abhängigkeitsfreie Rust-Core-Bibliothek (C-ABI v2) |
| `kr-material.exe` | 5.515.264 B | Go-CLI & lokaler MCP-Server (`stdio`, JSON-RPC 2.0, **37 Tools**) |
| `KR_Material_Studio.exe` | 3.922.830 B | Native C++20/OpenGL-GUI inkl. Mesh-Editor, Textur-Editor, Mesh-Engine & Fit/Rig-Studio (`Segoe UI 14pt`, Vollbild-responsiv) |
| `KR_Material_Studio_v2.exe` | 3.922.830 B | Identische Spiegelkopie des aktuellen GUI-Builds |

---

## 2. Gesamtarchitektur & Datenfluss

```mermaid
flowchart TB
    User["Benutzer / Desktop"] --> GUI["KR_Material_Studio.exe (C++20 / Win32 / OpenGL)"]
    Agent["KI-Agent (Antigravity / Codex / Gemini)"] --> MCP["kr-material.exe mcp serve (Go JSON-RPC 2.0)"]
    Script["Skripte / Terminal"] --> CLI["kr-material.exe (Go CLI)"]

    GUI -->|"C-ABI v2 (LoadLibrary / GetProcAddress)"| Rust["kr_mat_core.dll (Rust std)"]
    GUI -->|"runCLICapture (CreatePipe)"| CLI
    GUI --> ME["3D-Mesh-Editor (kr_mesh_editor.hpp)"]
    GUI --> TE["Textur-Editor (kr_texture_editor.hpp)"]
    ME <-->|"Live-Reload texDirOverride / optObj"| TE

    CLI -->|"C-ABI v2 (LazyDLL)"| Rust
    MCP --> CLI

    Rust --> DB[("data/material_index/materials_db.json")]
    Rust --> Mats["Materials/ (nur lesend!)"]
    Rust --> FBX["Streaming FBX-Parser / ZIP64"]

    CLI -->|"Authentifiziertes 127.0.0.1 TCP + Token"| Bridge["Blender Addon: KR Material Bridge"]
    CLI -->|"blender --background --python"| Headless["blender/headless/kr_headless.py"]
    Headless --> Exports["test_output/ (FBX, GLB, OBJ, BLEND, PNG)"]
    Headless --> Edited["test_output/edited_materials/"]
```

### Aufgabenverteilung der Sprachen

| Schicht | Technologie | Hauptverantwortung |
|---|---|---|
| **Core / Daten** | Rust (`edition 2021`, nur `std`) | Scannen, stabile IDs, SHA-256, CRC-32, RFC-1951 Inflate, Bildheader, PBR-Kanalklassifikation, ZIP/ZIP64, binäres FBX-Streaming, atomare JSON-DB, semantische DE/EN-Suche |
| **CLI / Automatisierung** | Go (`1.27`, nur stdlib) | Kommandozeile, Exit-Codes, Blender-Instanzauswahl, Headless-Aufrufe mit Timeout, JSON-RPC-2.0-MCP-Server (`30` Tools) |
| **GUI / Grafik / Editoren** | C++20 (`MinGW g++ 16.1`, Win32, OpenGL, WIC) | Virtualisierter Katalog, GLSL-PBR-Shader, LRU-VRAM-Cache, Auto-Sync, interaktiver 3D-Mesh-Editor, Textur-Editor mit automatischer Map-Synchronisierung |
| **3D-Backend / Export** | Python (`bpy` in Blender 5.3.1) | Live-Bridge im Blender-Hauptthread, Materialerzeugung, FBX/GLB/OBJ-Exporte inkl. Textur-Embedding & Rot-Kanal-Alpha-Fix, 4K-Map-Sync |
| **Compiler-Harness** | KR Unified Language (`.kr`) | `engine_kr\main.kr` prüft zur Build-Zeit den ABI-Handshake gegen `KR_BUILD\kr_mat_core.dll` |

---

## 3. Verzeichnisstruktur & Dateiinventar

```text
H:\KR_Flugstudio\KR_Material_Viewer\
├── Materials\                       # Originale Materialbibliothek (read-only!)
├── KR_BUILD\                        # Kompilierte Binaries & Objektdateien
├── src\
│   ├── abi\
│   │   └── kr_material_abi.h        # Stabile C-ABI v2 Spezifikation (72 Zeilen)
│   ├── rust\
│   │   └── kr_mat_core.rs           # Rust Core DLL, 0 externe Crates (1.883 Zeilen)
│   ├── go\
│   │   ├── go.mod                   # Moduldefinition (3 Zeilen)
│   │   └── main.go                  # Go CLI + MCP Server (1.199 Zeilen)
│   └── cpp\
│       ├── kr_material_studio.cpp   # Haupt-GUI, WIC, GLSL-PBR, Layout (1.911 Zeilen)
│       ├── kr_mesh_editor.hpp       # Nativer 3D-Mesh-Editor (1.082 Zeilen)
│       └── kr_texture_editor.hpp    # Nativer Textur-Editor + Map-Sync (740 Zeilen)
├── blender\
│   ├── kr_material_bridge\
│   │   └── __init__.py              # Installierbares Blender-Addon (12.818 B)
│   ├── headless\
│   │   └── kr_headless.py           # Headless-Runner für Export & Sync (28.542 B)
│   └── build_material_meshes.py     # Generator für .blend-Vorschauen (7.284 B)
├── engine_kr\
│   ├── Project.krproject            # KR Compiler IDE Projektdatei
│   └── main.kr                      # ABI-Verifikations-Harness (33 Zeilen)
├── plugins\
│   ├── antigravity\plugin.json      # Antigravity Plugin-Manifest
│   ├── mcp\mcp.json                 # Generische MCP-Server-Konfiguration
│   └── skills\kr-material-studio\   # Agenten-Skill-Dokumentation
├── data\
│   ├── material_index\              # materials_db.json, mesh_manifest.json
│   └── settings\                    # blender_bridges.json (laufende Instanzen)
├── cache\
│   ├── thumbnails\                  # Persistente Thumbnail-Vorschauen
│   ├── mesh_previews\               # Gerenderte 3D-Mesh-Vorschau-PNGs
│   └── editor_obj\                  # Gecachte OBJ-Arbeitskopien für Mesh-Editor
├── assets\
│   └── preview_meshes\              # 48 fertige .blend-Vorschaumeshes
├── test_output\
│   ├── mesh_exports\                # Standard-FBX/GLB/OBJ-Exporte
│   ├── edited_materials\            # Synchronisierte Textur-Sets (<id>_edited\)
│   └── editor_exports\              # Exporte aus Mesh- & Textur-Editor
├── screenshots\                     # Reale GUI-Prüfscreenshots
├── build.cmd                        # 4-stufiges Build-Skript (Rust -> Go -> C++ -> KR)
└── START_KR_MATERIAL_STUDIO.cmd     # Start-Skript für die native GUI
```

---

## 4. Build-System & KR Compiler IDE

Das zentrale Build-Skript [build.cmd](file:///H:/KR_Flugstudio/KR_Material_Viewer/build.cmd) baut alle vier Stufen vollständig **offline** über die installierte KR-Compiler-Toolchain (`H:\KR-Compiler\KR-Compiler-Windows-x64-v4.3.1`):

```cmd
:: [1/4] Rust Core DLL (Zero Warnings)
rustc --edition 2021 -O --crate-type cdylib -D warnings src\rust\kr_mat_core.rs -o KR_BUILD\kr_mat_core.dll

:: [2/4] Go CLI & MCP Server
pushd src\go && go build -o "%~dp0KR_BUILD\kr-material.exe" . && popd

:: [3/4] C++20 / OpenGL GUI + Editoren (Zero Warnings, statisch gelinkt)
g++.exe -std=c++20 -O2 -Wall -Wextra -Werror -static -mwindows src\cpp\kr_material_studio.cpp ^
  -lopengl32 -lgdi32 -luser32 -lole32 -luuid -lshell32 -lcomdlg32 -lcomctl32 -lpsapi ^
  -o KR_BUILD\KR_Material_Studio.exe

:: [4/4] KR Compiler IDE ABI-Harness
runtime\jdk\bin\java.exe -cp bin DesktopBuildHarness "%~dp0engine_kr" WINDOWS
```

### Wichtige Toolchain-Fakten
- **Zero-Dependency-Strategie:** Die lokale MinGW-Umgebung liefert kein `libgdiplus.a`, `libglu32.a`, `libdwmapi.a` oder `libwindowscodecs.a`. Deshalb nutzt die GUI ausschließlich `<wincodec.h>` (`-lole32 -luuid`), dynamisches `wglGetProcAddress` für GLSL und Win32-Standardcontrols (`-lcomctl32`).
- **Strenge Warnungsprüfung:** Rust mit `-D warnings`, C++20 mit `-Wall -Wextra -Werror`.
- **Statisches Linking:** `-static` verhindert fehlende `libstdc++-6.dll` / `libgcc_s_seh-1.dll` beim Start außerhalb der MSYS2-Shell.

---

## 5. Stabile C-ABI v2 (`src/abi/kr_material_abi.h`)

Alle Sprachgrenzen zwischen **Rust (`kr_mat_core.dll`)**, **C++** und **Go** laufen über eine einzige, panikfreie C-ABI (`KR_MAT_ABI_VERSION = 2`).

### Grundregeln
1. **Speicherbesitz ("Who allocates, frees"):** Jeder von Rust über `char** out_json` zurückgegebene String wird vom Rust-Allocator angelegt und **muss** über `kr_mat_free_string(ptr)` freigegeben werden. Niemals `free()` oder `delete[]` aufrufen!
2. **Encoding:** Alle Eingabe-Strings sind UTF-8, NUL-terminiert.
3. **Fehlerisolation:** Rust fängt Panics ab; jede Funktion gibt einen `int32_t`-Statuscode zurück.

### Fehlercodes

| Code | Konstante | Bedeutung |
|---:|---|---|
| `0` | `KR_OK` | Erfolg |
| `1` | `KR_ERR_INVALID` | Ungültiges Argument / Syntaxfehler |
| `2` | `KR_ERR_IO` | Dateisystem- oder Lesefehler |
| `3` | `KR_ERR_PARSE` | Ungültiges JSON-, ZIP- oder FBX-Format |
| `4` | `KR_ERR_NOT_FOUND` | Material, Datei oder Objekt existiert nicht |
| `5` | `KR_ERR_AMBIGUOUS` | Mehrdeutiger Materialname (Trefferliste im JSON) |
| `6` | `KR_ERR_SECURITY` | Pfad-Traversal, ZIP-Bomb oder unautorisierter Zugriff |
| `7` | `KR_ERR_INTERNAL` | Interner Fehler / Timeout |

### Exportierte Funktionen (20)

| Gruppe | Funktion | Signatur / Zweck |
|---|---|---|
| Basis | `kr_mat_abi_version()` | Liefert `2` (ABI-Kompatibilitätsprüfung) |
| Speicher | `kr_mat_free_string(ptr)` | Gibt JSON-Ausgabestrings im Rust-Allocator frei |
| Bibliothek | `kr_mat_scan_library(materials_dir, db_path, out_json)` | Indiziert `Materials\`, entfernt gelöschte Ordner, aktualisiert DB atomar |
| Bibliothek | `kr_mat_load_db(db_path, out_json)` | Lädt bestehende JSON-Datenbank |
| Suche | `kr_mat_search(db_path, query, filters_json, out_json)` | Semantische DE/EN-Suche mit Filterobjekt |
| Info | `kr_mat_inspect(db_path, id_or_name, out_json)` | Detaildaten eines Materials |
| Validierung | `kr_mat_validate(db_path, id_or_name, out_json)` | Prüft fehlende Kanäle, Auflösung, Normalmap, Alpha |
| Validierung | `kr_mat_validate_all(db_path, out_json)` | Validiert gesamten Bestand |
| Analyse | `kr_mat_duplicates(db_path, out_json)` | Exakte SHA-256-Duplikatgruppen |
| Analyse | `kr_mat_stats(db_path, out_json)` | Anzahl Materialien, Kanäle, Gesamtgröße, Kategorien |
| Metadaten | `kr_mat_rename(db_path, id_or_name, display_name, out_json)` | Ändert **nur** den Anzeigenamen (Ordner bleibt unverändert) |
| Metadaten | `kr_mat_categorize(db_path, id_or_name, category, out_json)` | Setzt Materialkategorie |
| Metadaten | `kr_mat_tag(db_path, id_or_name, add_csv, remove_csv, out_json)` | Fügt Tags hinzu oder entfernt sie |
| Metadaten | `kr_mat_favorite(db_path, id_or_name, value, out_json)` | Setzt Favoritenstatus (`0`/`1`) |
| Archive | `kr_mat_zip_inspect(zip_path, out_json)` | Prüft ZIP/ZIP64-Einträge ohne Voll-Dekompression |
| Archive | `kr_mat_zip_import(zip_path, materials_dir, db_path, no_overwrite, out_json)` | Sicherer ZIP-Import mit Path-Traversal-Schutz |
| Archive | `kr_mat_zip_export(db_path, id_or_name, out_zip, no_overwrite, out_json)` | Packt Materialpaket als ZIP |
| FBX | `kr_mat_fbx_inspect(fbx_path, out_json)` | Liest FBX-Metadaten, Materialien & eingebettete Texturen (Streaming) |
| FBX | `kr_mat_fbx_extract(fbx_path, out_dir, embedded_only, out_json)` | Extrahiert Texturen verlustfrei ohne Geometrie-Import |
| Benchmark | `kr_mat_synthetic_bench(count, out_db_path, out_json)` | Erzeugt synthetische Test-DBs (z. B. `500` / `1000` Einträge) |

### Codebeispiel: Aufruf aus C++20

```cpp
// DLL dynamisch laden (wie in kr_material_studio.cpp)
HMODULE dll = LoadLibraryW(L"KR_BUILD\\kr_mat_core.dll");
auto fnAbi  = reinterpret_cast<int32_t(*)()>(GetProcAddress(dll, "kr_mat_abi_version"));
auto fnScan = reinterpret_cast<int32_t(*)(const char*, const char*, char**)>(
                  GetProcAddress(dll, "kr_mat_scan_library"));
auto fnFree = reinterpret_cast<void(*)(char*)>(GetProcAddress(dll, "kr_mat_free_string"));

if (fnAbi() != 2) { /* ABI-Mismatch behandeln */ }

char* jsonOut = nullptr;
int32_t rc = fnScan("H:\\KR_Flugstudio\\KR_Material_Viewer\\Materials",
                    "H:\\KR_Flugstudio\\KR_Material_Viewer\\data\\material_index\\materials_db.json",
                    &jsonOut);
if (jsonOut) {
    std::string result(jsonOut);
    fnFree(jsonOut); // Pflicht: immer über Rust freigeben!
}
```

### Codebeispiel: Aufruf aus Go (`src/go/main.go`)

```go
func (c *Core) callOut(proc *syscall.LazyProc, args ...uintptr) (int, string) {
    var outPtr uintptr
    all := append(args, uintptr(unsafe.Pointer(&outPtr)))
    r1, _, _ := proc.Call(all...)
    return int(int32(r1)), readAndFree(c, outPtr)
}
```

---

## 6. Rust Core (`src/rust/kr_mat_core.rs`)

Der Rust-Kern ist absichtlich **komplett ohne externe Crates** implementiert (offline-garantiert, minimaler Audit-Aufwand).

### Wichtige Teilsysteme
- **Material-Indizierung & stabile IDs:** Durchläuft `Materials\<ordner>\`, ordnet Texturen über Namenskonventionen (`BaseColor`/`Albedo`/`Diffuse`, `NormalGL`/`NormalDX`/`nor_gl`, `Roughness`/`Glossiness`, `AO`, `Height`/`Displacement`/`Bump`, `Alpha`/`Opacity`, `ORM`/`ARM`/`RMA`) zu. Bestehende Metadaten (`display_name`, `category`, `tags`, `favorite`) bleiben beim Neu-Scannen erhalten.
- **Kryptographie & Integrität:** Eigenständige **SHA-256**- und **CRC-32**-Implementierungen für Duplikaterkennung und Archivprüfung.
- **ZIP/ZIP64 & Inflate:** Streaming-Reader für Archive mit Path-Traversal-Filter (`..`, Laufwerksbuchstaben, absolute Pfade werden mit `KR_ERR_SECURITY = 6` blockiert) und Dekompressions-Budget gegen ZIP-Bombs.
- **Nativer binärer FBX-Streaming-Parser:** Liest 32-Bit- und 64-Bit-FBX-Knotenoffsets direkt vom `File`-Stream, **überspringt Geometrie-, Skelett- und Animations-Arrays**, liest nur `Video`, `Texture`, `Material` und `Connections` und extrahiert eingebettete Binärtexturen verlustfrei anhand ihrer Dateisignatur.
- **Atomare Datenbank-Schreibung:** Schreibt erst in eine temporäre Datei und ersetzt `materials_db.json` anschließend atomar — schützt vor korrupten Indizes bei Programmabbruch.

---

## 7. Native C++20/OpenGL-GUI (`src/cpp/kr_material_studio.cpp`)

### Architektur-Highlights

1. **WIC-Bildpipeline (`decodeImageWIC`, `savePngWIC`):**
   - Nutzt die Windows Imaging Component (`IWICImagingFactory`) für hardwarenahes Dekodieren von PNG, JPG, TIFF, BMP u. a. mit optionalem Downsampling (`maxDim`) bereits im Decoder.
2. **Speicherbegrenzter LRU-GPU-Texturcache (`getOrLoadGPUTex`, `kMaxLRU = 10`):**
   - Nur aktiv benötigte Vorschau-Sets liegen im VRAM (verhindert den früheren Browser-Absturz ab ~51 Materialien).
   - Beim Verdrängen werden OpenGL-Texturen explizit mit `freeGPUTexSet` freigegeben.
   - Die Statusleiste zeigt live `RAM`, `GPU-Texturcache (geschätzt)`, `Aktive GPU-Sets` und `Thumbs`.
3. **GLSL-PBR-Shader (`kPBR_VS`, `kPBR_FS`, `drawPBRQuad`):**
   - Cook-Torrance/GGX-Mikrofacettenbeleuchtung, Smith-GGX-Geometrie, Fresnel-Schlick, Normal-Mapping (OpenGL & DirectX-Invertierung), Roughness/Glossiness-Umrechnung, Alpha-Cutout/Blending, Schachbrett-Hintergrund bei Transparenz, 3 Beleuchtungspresets (`Studio`, `Tageslicht`, `Dunkel`) und 6 Vorschauformen (`Kugel`, `Würfel`, `Zylinder`, `Ebene`, `Displacement`, `Testobjekt`).
   - Vergleichsmodus zeichnet zwei Materialien nebeneinander.
4. **Live-Auto-Sync mit `Materials\` (`computeMaterialsSignature`, `syncWithDiskIfNeeded`, `pruneStaleCaches`):**
   - Ein Timer prüft alle ~2 Sekunden die Verzeichnissignatur von `Materials\`.
   - Gelöschte Ordner verschwinden sofort (inkl. Bereinigung veralteter Thumbnails/GPU-Cache-Einträge), neue Ordner erscheinen automatisch.
5. **14pt-Typography & Vollbild-responsives Layout (`getUIFont`, `computeMainLayout`):**
   - Einheitliche `Segoe UI 14pt` (`CreateFontA(-19, ...)` mit `CLEARTYPE_QUALITY`).
   - `computeMainLayout(cw, ch)` berechnet alle Regionen dynamisch:
     - Linkes Katalograster skaliert die Spaltenzahl automatisch (`cols = max(2, (leftW + 10) / 186)` — z. B. 4 Spalten bei `1440×860`, 6 Spalten im Vollbild).
     - Rechte Seite (`39 %`, geklemmt `[496..680] px`) teilt `availH` bei vorhandenem 3D-Mesh exakt 50/50 zwischen OpenGL-PBR-Kugel und 3D-Mesh-Vorschau.
     - Alle 5 Button-Reihen, Dropdowns, Metadatenbox (`84 px`) und Statusleiste (`28 px`) skalieren fließend via `WM_SIZE`.
6. **Headless-CLI-Capture-Flags (für automatisierte visuelle Tests):**
   - `--preview <id> --geometry sphere|cube|cylinder|plane|disp --output <png>`
   - `--compare <id1> <id2> --output <png>`
   - `--capture <png> [--select <id>] [--maximize]` *(nutzt `PW_CLIENTONLY` + OpenGL-Framebuffer-Composing)*
   - `--capture-mesh-editor <id> --output <png> [--twist N] [--bend N] [--noise F] [--tex-dir <dir>] [--save-deformed-obj <obj>] [--maximize]`
   - `--capture-tex-editor <id> --output <png> [--brightness N] [--hue N] [--view 0..6] [--maximize]`

### GUI-Kommando-Brücke (`runCLICapture`)

Aktionen wie `FBX+Tex`, `GLB+Tex`, `OBJ+Tex`, `Asset Export`, `ZIP Import`, `Blender: Ausw.` laufen nicht blockierend über eigene Logik, sondern rufen über `CreatePipe` + `CreateProcessA` exakt dieselbe **`kr-material.exe`** auf, die auch KI-Agenten nutzen. Ergebniszeilen landen direkt im grünen Feedback-Banner der Metadatenbox.

---

## 8. Nativer 3D-Mesh-Editor (`src/cpp/kr_mesh_editor.hpp`)

Der Mesh-Editor läuft in einem eigenen Win32-Fenster (`KRMeshEditorWnd`, **14pt `Segoe UI`**, `WM_SIZE`-responsiv) mit dediziertem OpenGL-Kontext (24-Bit-Tiefenpuffer, `GL_ALPHA_TEST` mit Schwelle `0.5` für scharfe Pflanzenblätter).

### Datenstruktur `EditableMesh`

| Feld / Methode | Bedeutung |
|---|---|
| `origVerts` | Unveränderte Ausgangsgeometrie (für `Reset`) |
| `sculptVerts` | Aktuelle Basis nach Pinsel-Bearbeitungen / `Übernehmen` |
| `displayVerts` | Live-Ergebnis nach globalen Deformern (`Twist`, `Bend`, `Taper`, `Noise`, `Scale`) |
| `uvs`, `tris` | Original-UVs (`vt`) und fan-triangulierte Dreiecke (`TriRef`) — bleiben beim Verformen 100 % erhalten |
| `adj` | Vertex-Nachbarschaftsliste (max. 24 Nachbarn/Vertex) für den Laplacian-`Smooth`-Pinsel |
| `undoStack` | Bis zu `20` Voll-Snapshots von `sculptVerts` (`Strg+Z` oder Button) |
| `loadOBJ(path)` | Parst `v`, `vt`, `vn`, `f` (positive/negative Indizes, Quads/N-Gons) |
| `applyGlobalDeformers()` | Rechnet globale Verformungen auf `sculptVerts` -> `displayVerts` + glatte Normalen |
| `saveOBJ(outObj, texDir)` | Schreibt verformte `v`, neue `vn`, originale `vt`/`f` + relative `.mtl` + kopierte Texturen |

### Lade- & Exportfluss

1. **Laden:** Existiert `cache\editor_obj\<id>_obj\<id>.obj` noch nicht, ruft `openMeshEditor()` einmalig `kr-material blender export-mesh <id> --format obj --output cache\editor_obj` auf. Danach öffnet das Mesh sofort.
2. **Textur-Auflösung (`meUploadTexture`):** Bevorzugt `<id>_BaseColor_RGBA.png` (aus dem Textur-Editor oder dem Exporter), fällt sonst auf `BaseColor.png` / `4K_BaseColor.jpg` zurück.
3. **Interaktive Pinsel (`meApplyBrushAt`):**
   - **Grab (`Ziehen`):** Merkt sich beim `LMB`-Down alle Vertices im Bildschirmradius `brushRadiusPx` mit Kosinus-Falloff `w = 0.5 - 0.5 * cos(π * t)` und verschiebt sie entlang der Kamera-Rechts-/Oben-Vektoren.
   - **Inflate (`Aufblasen`):** Verschiebt Vertices entlang `vertNormals[i]` (`Shift` invertiert nach innen).
   - **Smooth (`Glätten`):** Bewegt Vertices innerhalb des Radius in Richtung des Mittelwerts ihrer Nachbarn in `adj[i]`.
4. **Globale Deformer (`applyGlobalDeformers`):**
   - Alle Verformungen sind relativ zur Bounding-Box-Höhe `t ∈ [0, 1]` (Boden = `0`, Spitze = `1`), sodass z. B. Pflanzen im Stammbereich stabil bleiben und sich zur Krone hin natürlich biegen/verdrehen.
5. **Speichern:**
   - **OBJ:** Direkt in C++ via `saveOBJ()` (sofort fertig, relative `.mtl` + Texturkopien).
   - **FBX / GLB:** Schreibt erst ein temporäres `*_deformed_tmp.obj` und ruft dann **`kr-material blender export-custom-mesh --material <id> --obj "<tmpObj>" [--tex-dir "<editedDir>"] --format fbx|glb --output "<target>"`** auf.

---

## 9. Nativer Textur-Editor mit Map-Sync (`src/cpp/kr_texture_editor.hpp`)

Der Textur-Editor (`KRTextureEditorWnd`, **14pt `Segoe UI`**, `WM_SIZE`-responsiv) bearbeitet **nur** eine Arbeitskopie der Haupttextur (`BaseColor`, bis `1024×1024` für 60 FPS im Editor) und hält sämtliche zugehörigen PBR-Maps synchron.

### Puffer-Architektur (`TextureEditorState`)

- `origBase` → unverändertes Original (Referenz für ΔL-Berechnung & Radierer)
- `paintBase` → Pinsel-Ebene (Ziel von Undo-Snapshots, max. 15 Schritte)
- `editBase` → Ergebnis nach `Helligkeit`, `Kontrast`, `Sättigung` und `Farbton` (YIQ-Rotation)
- `origNormal`/`syncNormal`, `origRough`/`syncRough`, `origHeight`/`syncHeight`, `origAO`/`syncAO`, `syncAlpha`, `syncBaseRGBA`

### Exakte Ableitungsformeln (`teRecomputeMaps`)

Aus jeder Änderung zwischen Original-Luminanz $L_{\text{orig}}$ und bearbeiteter Luminanz $L_{\text{edit}}$ wird die Differenz $\Delta L = L_{\text{edit}} - L_{\text{orig}}$ berechnet:

| Ziel-Map | Berechnung |
|---|---|
| **`Height.png`** | `clamp(H_orig + 0.75 * ΔL, 0.0, 1.0)` |
| **`Roughness.png`** | `clamp(R_orig + roughOff - 0.25 * ΔL, 0.04, 1.0)` |
| **`AO.png`** | `clamp(AO_orig * clamp(1.0 + 0.35 * ΔL, 0.5, 1.25), 0.0, 1.0)` |
| **`Normal.png` (OpenGL +Y)** | Zentrale Differenz `(gx, gy)` von `ΔL * (normalStr * 1.5)` wird auf den entpackten Original-Normalenvektor `(nx - gx, ny + gy, nz)` addiert und neu normiert |
| **`Opacity_Mask.png`** | Bei Quixel-Rot-Kanal-Masken (`R_mean > 0.01 && G_mean < 0.25 * R_mean`) wird der **Rot-Kanal** als Graustufenmaske `0..1` extrahiert |
| **`BaseColor_RGBA.png`** | `editBase.rgb` + `syncAlpha.r` über `savePngRGBAWIC` (erhält echten Alpha-Kanal!) |

### Live-Kopplung mit dem Mesh-Editor

In `kr_material_studio.cpp` verbindet `openTexEditorForMat` den Callback `onSyncedCb`:

```cpp
[](const std::string& mid, const fs::path& edDir) {
    if (KREditors::gME.wnd && KREditors::gME.mesh.matId == mid) {
        KREditors::gME.mesh.texDirOverride = edDir;
        KREditors::meUploadTexture(edDir);
        KREditors::meRender();
    }
}
```

Beim Klick auf **`Sync & Speichern`** schreibt der Textur-Editor alle PNGs + `manifest.json` nach `test_output\edited_materials\<id>_edited\` und lädt die neue Textur **sofort live** auf das offene 3D-Mesh.

*(Für vollauflösende 4K-Synchronisierung über CLI/MCP existiert dieselbe Ableitungslogik in `kr_headless.py` unter `sync-textures`.)*

---

## 10. Blender-Integration (`blender\`)

### 10.1 Live-Bridge Addon (`blender\kr_material_bridge\__init__.py`)
- Startet einen **nur lokal erreichbaren Loopback-TCP-Server** (`127.0.0.1`, dynamischer Port).
- Authentifizierung über kryptographisches `secrets.token_hex(16)`-Token; Registrierung laufender Instanzen in `data\settings\blender_bridges.json`.
- **Thread-Sicherheit:** Netzwerk-Thread legt Befehle in eine `queue.Queue`; ein persistenter `bpy.app.timers`-Callback (`_pump_queue`) führt alle `bpy`-Aufrufe sicher im **Blender-Hauptthread** aus.
- Keine generische Python-Ausführung (`exec`/`eval`) — nur feste Befehle: `status`, `scenes`, `objects`, `selected`, `materials`, `slots`, `apply`, `apply_batch`, `undo`.
- **Rot-Kanal-Erkennung in `_build_pbr_material`:** Prüft `Alpha`/`Opacity`-Bilder auf Quixel-Rot-Kanal-Packung und schaltet bei Treffer `ShaderNodeSeparateColor.Red -> Principled BSDF.Alpha`.

### 10.2 Headless Runner (`blender\headless\kr_headless.py`)
Wird von `kr-material.exe` über `H:\Blender\blender.exe --background --python kr_headless.py -- <cmd> ...` ausgeführt:

| Befehl | Funktion |
|---|---|
| `install-addon` | Kopiert `kr_material_bridge\__init__.py` in Blenders User-Addon-Ordner |
| `apply` | Wendet PBR-Material auf ein Objekt in einer `.blend` an und speichert neu |
| `apply-batch` | Wendet JSON-Batch-Zuweisungen atomar validiert an |
| `export-asset` | Exportiert einzelnes Material als markiertes Blender Asset (`.blend`) |
| `export-library` | Exportiert die gesamte Bibliothek als `.blend` (optional `--pack-textures`) |
| `export-mesh` | Exportiert Vorschaumesh (`.blend` oder Fallback-Kugel) als `fbx`/`glb`/`obj`/`all` |
| `export-custom-mesh` | Importiert verformtes `--obj` + optional `--tex-dir` und exportiert als `fbx`/`glb`/`obj`/`all` |
| `sync-textures` | Berechnet vollauflösende (z. B. 4K) synchronisierte PBR-Maps + `manifest.json` |

### 10.3 Warum der Export-Nodegraph beim Export umgebaut wird
Standardmäßig würde Blenders glTF-/FBX-Exporter bei komplexen Node-Graphen drei kritische Fehler produzieren:
1. **`BaseColor` × `AO` (`ShaderNodeMix`)** → glTF/FBX lassen `baseColorTexture` fallen oder liefern falsche Ergebnisse.
2. **`Normal Map` → `Bump` → `BSDF.Normal`** → glTF exportiert **`Bump` statt der echten `Normal`-Map** als `normalTexture`.
3. **Quixel-Rot-Kanal-`Opacity.jpg` (z. B. `wk1ncbxja`, `uddmcgbia`)** → `R_mean = 0.361 / 0.089`, `G ≈ 0, B ≈ 0`. Blender mittelt die RGB-Luminanz auf max. **`0.314`** (**0 % deckende Pixel > 0,5**), sodass Bäume und Gras im Viewer als weiße, halbtransparente Geister erscheinen.

**Lösung in `kr_headless.py` (`export-mesh` / `export-custom-mesh`):**
- Erzeugt temporär eine saubere **RGBA-PNG** (`RGB` aus `BaseColor` im `Non-Color`-Rohmodus ohne Doppel-Gamma, `A` aus dem Rot-Kanal bzw. Graustufenwert `0..1`).
- Verdrahtet `BaseColor(_RGBA)` direkt an `BSDF.Base Color` (ohne `AO`-`Mix`) und `Normal_OpenGL` direkt an `Normal Map -> BSDF.Normal` (ohne `Bump`).
- Setzt für **GLB** `ShaderNodeMath(GREATER_THAN, 0.5) -> BSDF.Alpha` und `use_backface_culling = False`, sodass **`"alphaMode": "MASK"`** und **`"doubleSided": true`** exportiert werden.
- Kopiert für **OBJ** die tatsächlichen Texturen (`BaseColor_RGBA.png`, `Opacity_Mask.png`, `Normal`, `Roughness`) direkt in den Zielordner und normalisiert **alle** `map_*`-Zeilen in der `.mtl` auf reine **relative Dateinamen** (entfernt `C:/...`-Pfade).

---

## 11. Go CLI & MCP-Server (`src/go/main.go`)

### Wichtigste CLI-Befehle

```cmd
:: Diagnose & Status
kr-material doctor
kr-material version
kr-material status

:: Bibliothek & Suche
kr-material library scan [dir]
kr-material library list | stats | refresh | rebuild-index | duplicates | validate
kr-material search "rauer brauner Naturstein" [--category K] [--channel C] [--resolution N] [--alpha]
kr-material inspect <id>
kr-material validate <id>
kr-material rename <id> "Neuer Anzeigename"
kr-material favorite <id> --set true|false

:: Import / Export & FBX
kr-material import <zip_or_dir>
kr-material export <id> --output <file.zip>
kr-material fbx inspect <file.fbx>
kr-material fbx extract <file.fbx> --output <dir> [--backend native|blender]

:: Blender & 3D-Exporte
kr-material blender status | instances | objects | selected | slots --object <name>
kr-material blender apply <mat> --selected | --object <name> [--slot N]
kr-material blender export-asset <mat> --output <dir>
kr-material blender export-library [--pack-textures] --output <file.blend>
kr-material blender export-mesh <mat> --format fbx|glb|obj|all --output <dir_or_file>
kr-material blender export-custom-mesh --material <id> [--obj <deformed.obj>] [--tex-dir <dir>] --format fbx|glb|obj|all --output <path>

:: Textur-Synchronisierung (Headless 4K)
kr-material texture sync <mat> [--brightness N] [--contrast N] [--saturation N] [--hue N] [--roughness-offset F] [--normal-strength F] --output <dir>

:: MCP-Server (stdio, JSON-RPC 2.0)
kr-material mcp serve
```

### MCP-Server (`37` Tools, `protocolVersion: "2024-11-05"`)

| Kategorie | Registrierte Tools |
|---|---|
| Bibliothek & Suche (14) | `kr_material_doctor`, `kr_material_search`, `kr_material_list`, `kr_material_inspect`, `kr_material_validate`, `kr_material_preview`, `kr_material_compare`, `kr_material_import`, `kr_material_export`, `kr_material_rename`, `kr_material_categorize`, `kr_material_tag`, `kr_material_library_stats`, `kr_material_library_refresh` |
| FBX (3) | `kr_fbx_inspect`, `kr_fbx_extract`, `kr_fbx_import` |
| Blender (12) | `kr_blender_status`, `kr_blender_instances`, `kr_blender_list_objects`, `kr_blender_selected_objects`, `kr_blender_material_slots`, `kr_blender_apply_material`, `kr_blender_apply_batch`, `kr_blender_undo`, `kr_blender_export_asset`, `kr_blender_export_library`, `kr_blender_export_mesh`, `kr_blender_export_custom_mesh` |
| Texturen (1) | `kr_texture_sync` |
| Mesh-Engine (3) | `kr_engine_list`, `kr_engine_generate_viking`, `kr_engine_generate_garment` |
| Fit & Rig Studio (4) | `kr_fit_surface`, `kr_fit_contact`, `kr_fit_physics`, `kr_fit_rig_transfer` |

*(Hinweis: Summe = 37 Tools in `mcpToolDefs()`.)*

### Beispiel: MCP-Toolaufruf (`stdio`)

```json
{
  "jsonrpc": "2.0",
  "id": 1,
  "method": "tools/call",
  "params": {
    "name": "kr_texture_sync",
    "arguments": {
      "material": "wk1ncbxja",
      "brightness": 12,
      "hue": 40,
      "normal_strength": 2.2,
      "output": "H:\\KR_Flugstudio\\KR_Material_Viewer\\test_output\\edited_materials\\wk1ncbxja_autumn"
    }
  }
}
```

### Einbindung in lokale KI-Agenten (`plugins\mcp\mcp.json`)

```json
{
  "mcpServers": {
    "kr-material-studio": {
      "command": "H:\\KR_Flugstudio\\KR_Material_Viewer\\KR_BUILD\\kr-material.exe",
      "args": ["mcp", "serve"],
      "env": {}
    }
  }
}
```

---

## 12. Erweiterungen in `V_2`: Mesh-Engine, Auto-Texturen & Fit/Rig-Studio

### 12.1 Integrierte Mesh-Engine (`src/cpp/kr_mesh_engine.hpp`)
- **Eigene C++20-Prozedural-Engine (`engBuildNativePrimitive`, 0 ms):** 9 Grundformen (`Kugel`, `Würfel`, `Zylinder`, `Kegel`, `Torus`, `Terrain/Hügel` 4-Oktaven-FBM, `Felsen/Boulder`, `Pflanzen-Büschel`, `Gefäß/Schüssel`) mit Live-Parametern (`Größe`, `Höhe`, `Segmente`, `Noise`, `Seed`).
- **`H:\KR-Garment-Studio` (300 Schnitte):** liest `addon\cuts.tsv` live, ruft `KR_GARMENT.cmd create --factory` auf, kopiert reale 2K-Stofftexturen aus `Material\factory\<fabric>\<hash>\` (über `report.json`) direkt neben `garment.obj`.
- **`H:\KR-Garment-Studio-objekts` (100 Objekte + 30 Materialien):** liest `addon\viking_catalog.json` live, ruft `KR_VIKING.cmd create` auf und kopiert reale PBR-Texturen aus `Material\<mat>\` neben die erzeugte `.obj`.
- **Automatischer Textur-Fallback (`engGenerateAutoPBR` & `kr_headless.py`):** Nur wenn **keine** reale Textur gefunden wird, werden nahtlose prozedurale PBR-Maps (`BaseColor`, `Normal`, `Roughness`, `Height`, `AO` bzw. `Opacity_Mask` + `BaseColor_RGBA` für Pflanzenbüschel) erzeugt. Reale Texturen haben immer Vorrang.

### 12.2 Universelles Fit- & Rig-Studio (`blender/kr_fit_engine.py`, `src/cpp/kr_fit_studio.hpp`)
Verallgemeinert die BVH-, Laplacian- und Gewichtstransfer-Algorithmen aus `KR-Garment-Studio` auf **beliebige Meshes** (Rüstungen, Robotik, Fahrzeuge, Verkleidungen, Stoff, Requisiten):

| Modus | CLI | Funktion |
|---|---|---|
| **Surface Fit** | `kr-material fit surface-fit` | `BVHTree`-Projektion (`nearest`/`normal`), Clearance (mm), Laplacian-Glättung, Re-Clamp auf Mindestabstand |
| **Contact Fit** | `kr-material fit contact-fit` | Starre Schalen (`all\|top\|front\|back\|band`), `offset_mm`, `SOLIDIFY` (`thickness_mm`), `BEVEL` (`bevel_mm`), Box-UVs, BVH-Check |
| **Physikalische Anpassung** | `kr-material fit physics-fit` | Echte Blender-`CLOTH`-+`COLLISION`-Simulation über beliebige Kollisionskörper, automatisches Zentrieren, Einbacken & Clamping |
| **Rig Transfer** | `kr-material fit rig-transfer` | Filtert glTF-`Icosphere`-Hilfsmeshes aus, überträgt Armature + normierte baryzentrische Vertex-Gewichte (`--max-influences`, Smoothing) |

## 13. Erweiterungsleitfaden (How-To für Entwickler)

### A. Neuen Deformer im 3D-Mesh-Editor hinzufügen
1. Parameter in `EditableMesh` (`src/cpp/kr_mesh_editor.hpp`) ergänzen (z. B. `float pinch = 0.0f;`).
2. Transformation in `EditableMesh::applyGlobalDeformers()` einbauen (immer vor `recomputeNormalsAndBuffers()`).
3. Control-ID in `MeshCtrlID` hinzufügen, Trackbar in `meWndProc` (`WM_CREATE`) erzeugen, in `meLayoutControls()` positionieren und in `WM_HSCROLL` auswerten.
4. In `meSyncSlidersFromState()` und `resetAll()` / `bakeDeformers()` zurücksetzen.

### B. Neue synchronisierte PBR-Map im Textur-Editor ergänzen
1. `RGBAImage origX, syncX;` in `TextureEditorState` (`src/cpp/kr_texture_editor.hpp`).
2. In `openTextureEditor()` via `makeResizedOrSolid()` laden.
3. In `teRecomputeMaps()` aus `origX` und `deltaL` berechnen.
4. In `teSaveAndSyncAll()` per `savePngRGBAWIC()` speichern und in `blender/headless/kr_headless.py` (`sync-textures` + `find_override`) spiegeln.

### C. Neues CLI-Kommando + MCP-Tool hinzufügen
1. Handler in `executeCommand()` (`src/go/main.go`) ergänzen.
2. Tool-Definition in `mcpToolDefs()` registrieren.
3. Dispatch-`case` im `runMCPServer()`-`switch` auf `executeCommand()` mappen.
4. Mit `go build` neu bauen und per `tools/list` über `stdin` verifizieren.

### D. Neue Rust-C-ABI-Funktion hinzufügen
1. Prototyp in `src/abi/kr_material_abi.h` deklarieren und `KR_MAT_ABI_VERSION` hochzählen, falls sich bestehende Signaturen ändern.
2. `#[no_mangle] pub extern "C" fn ...` mit Panic-Schutz in `src/rust/kr_mat_core.rs` exportieren.
3. In Go (`loadCore`) und C++ (`CoreAPI::init`) per `GetProcAddress` / `LazyProc` binden.

---

## 13. Bekannte Eigenheiten, Sicherheit & Wartungshinweise

- **Originaldaten unveränderbar:** Keine Funktion in Rust, C++, Go oder Python darf Dateien in `Materials\` überschreiben oder löschen.
- **Lokale Kommunikation:** `kr_material_bridge` bindet ausschließlich an `127.0.0.1` mit Zufallstoken — niemals an `0.0.0.0`.
- **Win32-Button-Texte:** Ein einzelnes `&` wird als Tastenkürzel-Unterstrich (`_`) gerendert; in Texten immer `&&` verwenden (z. B. `"Sync && Speichern"`).
- **GCC 16 (`-Werror=free-nonheap-object`):** Bei `loadSlot`-Hilfsfunktionen `std::initializer_list<const char*>` statt `std::vector<std::string>` verwenden, da sonst der GCC-16-Optimizer eine False-Positive-Warnung auslöst.
- **Go `go vet`:** In `src/go/main.go:134` existiert eine bekannte `unsafe.Pointer`-Warnung beim Lesen des Rust-C-Strings über `readAndFree`; `go build` kompiliert fehlerfrei.
- **Windows-Dateisperren:** Läuft `KR_Material_Studio.exe` während `build.cmd`, blockiert Windows das Überschreiben der `.exe` / `.dll`. Vor dem finalen Build das Fenster schließen.
- **Blender 5.3.1:** `ShaderNodeTexSky.sky_type` besitzt kein `'NISHITA'` mehr (aktuell `'MULTIPLE_SCATTERING'`); `Material.use_nodes` ist bei neu erzeugten Materialien nicht mehr erforderlich.
- **GUI-Skalierung bei Tests:** `PrintWindow` benötigt Flag `PW_CLIENTONLY` (`1`), sonst schneidet der nicht-cliente Rahmen die obere Dropdown-Leiste und den unteren Rand ab.
