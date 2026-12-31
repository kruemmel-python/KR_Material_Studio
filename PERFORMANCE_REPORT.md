# Performance- & Speicherbericht — KR Material Studio v2.0.0

## Reale Messwerte (dieser Rechner)
- Vollständiger Erst-Scan der realen Bibliothek (**95 Materialien, 818 Dateien, 1.703,39 MiB inkl. SHA-256**): **13.951 ms**
- Synthetische Such-Benchmarks (eindeutig als synthetisch gekennzeichnet, `test_output/bench_*.json`):
  - **95 Einträge**: `7.914 ms`
  - **500 Einträge**: `12.750 ms`
  - **1.000 Einträge**: `27.126 ms`
- Speicherarchitektur: LRU-Cache begrenzt auf maximal **10 aktive GPU-Detail-Sets** (`maxDim = 1024` pro Textur); Katalog-Thumbnails werden lazy mit `160px` dekodiert. Der frühere Browser-Abbruch bei ~51 Materialien tritt nativ nicht mehr auf.
