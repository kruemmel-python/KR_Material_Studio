# Blender-Integration, FBX-Extraktor, Lizenzen & Changelog

## Blender-Integration (`BLENDER_INTEGRATION.md` Zusammenfassung)
- Addon: `blender/kr_material_bridge/__init__.py` (installiert in `Blender\5.3\scripts\addons\kr_material_bridge`).
- Authentifizierte Loopback-TCP-Bridge (`127.0.0.1`, Zufallstoken, `bpy.app.timers` Hauptthread-Ausführung, keine beliebige Codeausführung).
- Headless-Verarbeitung: `blender/headless/kr_headless.py`.

## FBX-Extraktor (`FBX_EXTRACTOR.md` Zusammenfassung)
- Nativer Rust-Streaming-Parser in `src/rust/kr_mat_core.rs` (`--backend native`): überspringt Geometrie/Animationen, liest `Video`/`Content`/`Filename`/`Material`/`Texture`/`Connections`, prüft Integer-Grenzen und Verschachtelungstiefe, erkennt Formate per Magic-Bytes, dedupliziert per SHA-256.
- Bisheriger Blender-Fallback (`extract_fbx_textures.py` / `--backend blender`) bleibt unverändert erhalten.

## Lizenzen (`LICENSES.md` Zusammenfassung)
- Keine externen Drittanbieter-Crates oder Node/npm-Pakete eingebunden.
- Verwendet ausschließlich Rust `std`, Go `std`, C++20 `std` sowie Standard-Windows-APIs (Win32, OpenGL, WIC).
- Originaltexturen in `Materials/`: Herkunft/Lizenz bleiben als `unknown` markiert, sofern keine Lizenzdatei vorliegt.

## Changelog
- **2.0.0 (2026-12-31)**: Vollständig native Windows-x64-Anwendung (C++20/OpenGL GLSL PBR + Rust Core + Go CLI/MCP + KR Compiler ABI Harness + Blender 5.3.1 Bridge).
