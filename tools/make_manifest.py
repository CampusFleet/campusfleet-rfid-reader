#!/usr/bin/env python3
"""
Stages a release: copies the flash images out of build/ with fixed names and writes manifest.json + SHA256SUMS.

    python3 tools/make_manifest.py build dist

The platform pins `version` and `files` from manifest.json (platform src/lib/rfid-reader/firmware.ts) and refuses
a download whose size or SHA-256 differs.
"""
import hashlib
import json
import os
import re
import shutil
import sys

NAMES = {
    "bootloader": "bootloader.bin",
    "partition-table": "partition-table.bin",
    "otadata": "ota_data_initial.bin",
    "app": "campusfleet-rfid-reader.bin",
}


def idf_version(idf_path: str) -> str:
    """ESP-IDF version the build used, from tools/cmake/version.cmake (e.g. v5.5.6)."""
    try:
        text = open(os.path.join(idf_path, "tools", "cmake", "version.cmake"), encoding="utf-8").read()
        parts = [re.search(rf"IDF_VERSION_{k} (\d+)", text).group(1) for k in ("MAJOR", "MINOR", "PATCH")]
        return "v" + ".".join(parts)
    except (OSError, AttributeError):
        return os.environ.get("IDF_VERSION", "")


def main() -> None:
    build, dist = sys.argv[1], sys.argv[2]
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    version = open(os.path.join(root, "version.txt"), encoding="utf-8").read().strip()
    args = json.load(open(os.path.join(build, "flasher_args.json"), encoding="utf-8"))
    desc = json.load(open(os.path.join(build, "project_description.json"), encoding="utf-8"))
    if desc.get("project_version") != version:
        sys.exit(f"build is {desc.get('project_version')}, version.txt is {version}")

    os.makedirs(dist, exist_ok=True)
    files = []
    for offset, rel in sorted(args["flash_files"].items(), key=lambda kv: int(kv[0], 16)):
        base = os.path.basename(rel)
        kind = "bootloader" if base == "bootloader.bin" else "partition-table" if base == "partition-table.bin" else "otadata" if base == "ota_data_initial.bin" else "app"
        name = NAMES[kind]
        src = os.path.join(build, rel)
        shutil.copyfile(src, os.path.join(dist, name))
        data = open(src, "rb").read()
        files.append({"name": name, "offset": int(offset, 16), "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})

    settings = args.get("flash_settings", {})
    manifest = {
        "name": "CampusFleet RFID reader",
        "version": version,
        "chip": "ESP32",
        "protocol": 1,
        "idf": idf_version(desc.get("idf_path", "")),
        # CI passes the commit it built; a local build has the project's git describe.
        "commit": os.environ.get("GITHUB_SHA") or desc.get("git_revision", ""),
        "flash": {"mode": settings.get("flash_mode"), "freq": settings.get("flash_freq"), "size": settings.get("flash_size")},
        "files": files,
    }
    with open(os.path.join(dist, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
        f.write("\n")
    with open(os.path.join(dist, "SHA256SUMS"), "w", encoding="utf-8") as f:
        for item in files:
            f.write(f"{item['sha256']}  {item['name']}\n")
    print(json.dumps(manifest, indent=2))


if __name__ == "__main__":
    main()
