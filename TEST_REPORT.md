# Testbericht — KR Material Studio v2.0.0

Alle Ergebnisse stammen aus realen lokalen Ausführungen auf dieser Maschine (Blender 5.3.1, AMD Radeon RX 6500M, Rust 1.97.0, Go 1.27.0, g++ 16.1.0, KR Compiler IDE v4.3.1).

| Testbereich | Status | Gemessenes Ergebnis |
|---|---|---|
| Rust Core (`-D warnings`) | PASS | `KR_BUILD/kr_mat_core.dll` (1.631.316 Bytes), 0 Warnungen |
| Go CLI/MCP | PASS | `KR_BUILD/kr-material.exe`, `doctor` OK, ABI v2 |
| C++20 / OpenGL GUI (`-Wall -Wextra -Werror`) | PASS | `KR_BUILD/KR_Material_Studio.exe` (3.535.817 Bytes), 0 Warnungen |
| KR Compiler IDE Harness | PASS | `DesktopBuildHarness` Exit-Code 0 (`engine_kr`) |
| Bestand `Materials/` | PASS | 95 Materialordner, 818 Dateien, 817 Kanäle, 1.786.131.869 Bytes, 95/95 valid |
| Duplikaterkennung (SHA-256) | PASS | 2 exakte Duplikatgruppen erkannt (`feather_*` Alpha, `rock/soil/forest_ground` Alpha) |
| Semantische Suche | PASS | `rauer brauner Naturstein` → `rock`; `grüne Baumblätter --alpha` → 5 Treffer |
| ZIP-Export | PASS | `test_output/bark_test.zip` (3 Dateien, 18.139.198 Bytes) |
| Nativer FBX-Streaming-Parser | PASS | `sample_test.fbx` (synthetisch, v7400): 1 eingebettete 2K-PNG extrahiert, SHA-256 identisch, Material `TestMat` zugeordnet |
| Blender 5.3.1 Praxistest | PASS | Addon installiert, 6 Materialien per Batch headless zugewiesen, neu geöffnet, Farbräume geprüft, `blender_test_render.png` gerendert, Asset `bark.blend` exportiert |
| MCP stdio Server | PASS | `initialize`, `tools/list` (27 Tools), `kr_material_doctor`, `kr_material_search`, Fehlercode 4 bei ungültiger ID |
| GUI & PBR Rendering | PASS | `screenshots/gui_live.png`, `test_output/preview_bark.png`, `test_output/compare_bark_rock.png` visuell geprüft |

## Offene / nicht durchgeführte Tests
- Keine reale ~1,6-GB-FBX-Datei im Arbeitsbereich vorhanden (nur synthetischer v7400-Binary-FBX-Test ausgeführt).
- Keine gleichzeitige Live-Prüfung mit mehreren parallel laufenden Blender-GUI-Instanzen durchgeführt (Single-Instance/Headless vollständig geprüft).
