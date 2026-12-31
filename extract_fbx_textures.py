
import bpy
import sys
import re
import json
import hashlib
from pathlib import Path

def main():
    args = sys.argv[sys.argv.index("--") + 1:]

    if len(args) != 2:
        raise RuntimeError(
            "Usage: script.py -- input.fbx output_directory"
        )

    source = Path(args[0]).resolve()
    target = Path(args[1]).resolve()

    if not source.is_file():
        raise FileNotFoundError(source)

    target.mkdir(parents=True, exist_ok=True)

    bpy.ops.wm.read_factory_settings(use_empty=True)

    print(f"[IMPORT] {source}", flush=True)

    bpy.ops.import_scene.fbx(
        filepath=str(source),
        use_image_search=False,
        use_anim=False
    )

    extensions = {
        "PNG": ".png",
        "JPEG": ".jpg",
        "TARGA": ".tga",
        "TARGA_RAW": ".tga",
        "TIFF": ".tif",
        "BMP": ".bmp",
        "OPEN_EXR": ".exr",
        "HDR": ".hdr",
        "WEBP": ".webp",
        "DDS": ".dds"
    }

    def detect_extension(data, fallback):
        if data.startswith(b"\x89PNG\r\n\x1a\n"):
            return ".png"
        if data.startswith(b"\xff\xd8\xff"):
            return ".jpg"
        if data.startswith(b"DDS "):
            return ".dds"
        if data.startswith(b"BM"):
            return ".bmp"
        if data.startswith(b"\x76\x2f\x31\x01"):
            return ".exr"
        return fallback

    manifest = []
    hashes = {}
    missing = []
    extracted = 0

    for image in bpy.data.images:
        if image.source in {"GENERATED", "VIEWER"}:
            continue

        packed = list(image.packed_files)
        original = bpy.path.abspath(image.filepath)
        payloads = []

        if packed:
            for index, item in enumerate(packed):
                payloads.append((
                    item.filepath or original or image.name,
                    bytes(item.packed_file.data),
                    index
                ))
        else:
            path = Path(original)

            if not path.is_file():
                path = source.parent / Path(original).name

            if path.is_file():
                payloads.append((
                    path.name,
                    path.read_bytes(),
                    0
                ))
            else:
                missing.append({
                    "image": image.name,
                    "path": original
                })
                print(f"[MISSING] {image.name}", flush=True)
                continue

        for filename, data, index in payloads:
            digest = hashlib.sha256(data).hexdigest()

            if digest in hashes:
                destination = hashes[digest]
            else:
                filename = Path(filename.replace("\\", "/")).name

                stem = re.sub(
                    r'[<>:"/\\|?*\x00-\x1f]',
                    "_",
                    Path(filename).stem
                ).strip(" .") or "texture"

                extension = detect_extension(
                    data,
                    Path(filename).suffix
                    or extensions.get(image.file_format, ".bin")
                )

                destination = target / (stem + extension)

                counter = 1

                while destination.exists():
                    destination = target / (
                        f"{stem}_{counter:03d}{extension}"
                    )
                    counter += 1

                destination.write_bytes(data)
                hashes[digest] = destination
                extracted += 1

                print(
                    f"[OK] {destination.name} "
                    f"({len(data) / 1048576:.2f} MiB)",
                    flush=True
                )

            manifest.append({
                "image": image.name,
                "file": destination.name,
                "width": image.size[0],
                "height": image.size[1],
                "colorspace": image.colorspace_settings.name,
                "bytes": len(data),
                "sha256": digest,
                "embedded": bool(packed),
                "index": index
            })

    report = {
        "source": str(source),
        "unique_textures": extracted,
        "image_references": len(manifest),
        "missing": missing,
        "textures": manifest
    }

    (target / "manifest.json").write_text(
        json.dumps(report, indent=2, ensure_ascii=False),
        encoding="utf-8"
    )

    print("\n========== RESULT ==========")
    print(f"Extracted: {extracted}")
    print(f"Missing:   {len(missing)}")
    print(f"Output:    {target}")

    if missing:
        raise RuntimeError(
            f"{len(missing)} external textures unavailable."
        )

if __name__ == "__main__":
    main()
