# Architektur & C-ABI-Spezifikation (v2.0.0)

## Sprachaufteilung
1. **C++20 (`KR_Material_Studio.exe`)**: Win32 GUI, OpenGL GLSL `#version 120` PBR-Shader (GGX, Smith-GGX, Fresnel-Schlick, ACES), WIC Decode/Encode, LRU-Texturcache.
2. **Rust (`kr_mat_core.dll`)**: Dateisystem-Indizierung, persistente Datenbank (`data/material_index/materials_db.json`, atomares Schreiben), semantische Suche, SHA-256, CRC-32, ZIP/ZIP64-Streaming, nativer binärer FBX-Parser.
3. **Go (`kr-material.exe`)**: CLI, JSON-Ausgabe, MCP stdio JSON-RPC 2.0 Server (27 Tools), authentifizierter Loopback-Client zur Blender-Bridge, Headless-Blender-Prozesssteuerung.

## C-ABI (`src/abi/kr_material_abi.h`, Version 2)
- Rückgabetyp: `int32_t` (`0=OK`, `1=INVALID`, `2=IO`, `3=PARSE`, `4=NOT_FOUND`, `5=AMBIGUOUS`, `6=SECURITY`, `7=INTERNAL`).
- Speicherbesitz: Alle von `kr_mat_core.dll` allokierten `char*`-Strings müssen über `kr_mat_free_string()` freigegeben werden.
- Fehlerisolation: Alle Exporte sind in `std::panic::catch_unwind` gekapselt; keine Panics über Sprachgrenzen.
