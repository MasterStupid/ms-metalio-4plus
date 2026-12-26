#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 MasterStupid
# SPDX-License-Identifier: Apache-2.0
"""Stage the Mstupid Web Flasher site and verified ESP32-S31 OTA/USB artifacts for GitHub Pages."""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FLASH_DIR = ROOT / "flash"
DEFAULT_ORIGIN = "https://masterstupid.github.io/ms-metalio-4plus/"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify_s31_app(app_path: Path, expected_version: str, expected_project: str = "Mstupid_Metalio_S31") -> None:
    data = app_path.read_bytes()
    if len(data) < 288 or data[0] != 0xE9 or struct.unpack_from("<I", data, 32)[0] != 0xABCD5432:
        raise ValueError(f"Invalid ESP app image header: {app_path}")
    chip_id = struct.unpack_from("<H", data, 12)[0]
    if chip_id != 32:
        raise ValueError(f"Expected ESP32-S31 chip_id=32, got {chip_id}")
    version = data[48:80].split(b"\0")[0].decode("ascii")
    project = data[80:112].split(b"\0")[0].decode("ascii")
    if project != expected_project:
        raise ValueError(f"Project mismatch: expected {expected_project}, got {project}")
    if version != expected_version:
        raise ValueError(f"Version mismatch: expected {expected_version}, got {version}")


def copy_licenses(output: Path) -> None:
    shutil.copy2(ROOT / "LICENSE", output / "LICENSE")
    shutil.copy2(ROOT / "THIRD_PARTY_NOTICES.md", output / "THIRD_PARTY_NOTICES.md")
    lic_out = output / "licenses"
    lic_out.mkdir(parents=True, exist_ok=True)
    for src in sorted((ROOT / "licenses").glob("*")):
        if src.is_file():
            shutil.copy2(src, lic_out / src.name)
    for extra_src, dest_name in [
        (ROOT / "components/jpegdec/LICENSE", "JPEGDEC-APACHE-2.0.txt"),
        (ROOT / "components/read_pico_search/LICENSE.pypinyin", "PYPINYIN-MIT.txt"),
        (ROOT / "main/assets/OFL-Noto.txt", "OFL-Noto.txt"),
        (ROOT / "components/epdiy/LICENSE", "EPDIY-LGPL-3.0.txt"),
    ]:
        if extra_src.is_file():
            shutil.copy2(extra_src, lic_out / dest_name)


def stage(output: Path, package_dir: Path | None = None, usb_zip: Path | None = None, origin: str = DEFAULT_ORIGIN) -> None:
    origin = origin.strip()
    if ".github.io/" in origin.lower():
        origin = origin.lower()
    origin = origin.rstrip("/") + "/"
    if output.exists():
        shutil.rmtree(output)
    output.mkdir(parents=True, exist_ok=True)

    # Copy static Web Flasher assets from flash/
    for item in FLASH_DIR.iterdir():
        dest = output / item.name
        if item.is_dir():
            shutil.copytree(item, dest, dirs_exist_ok=True)
        else:
            shutil.copy2(item, dest)

    copy_licenses(output)
    (output / ".nojekyll").touch()

    if package_dir is None:
        print("Staged static Mstupid Web Flasher (no prebuilt firmware package supplied).")
        return

    package_dir = package_dir.resolve()
    manifest_path = package_dir / "manifest.json"
    if not manifest_path.is_file():
        raise FileNotFoundError(f"Missing manifest.json in {package_dir}")

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    version = manifest["version"]
    project = manifest["project"]
    if project != "Mstupid_Metalio_S31":
        raise ValueError(f"Refusing to stage non-Mstupid project: {project}")

    firmware_dir = output / "firmware"
    firmware_dir.mkdir(parents=True, exist_ok=True)

    # Validate & stage all flash parts referenced by manifest.json
    parts = manifest["builds"][0]["parts"]
    expected_files = {"bootloader.bin", "partitions.bin", "ota_data_initial.bin", "firmware.bin"}
    found_files = set()
    staged_parts = []
    for part in parts:
        name = part["path"]
        src = package_dir / name
        if not src.is_file():
            raise FileNotFoundError(f"Missing flash part: {src}")
        actual_size = src.stat().st_size
        actual_sha = sha256_file(src)
        if actual_size != part["size"] or actual_sha != part["sha256"]:
            raise ValueError(f"Integrity mismatch for {name}")
        if name == "firmware.bin":
            verify_s31_app(src, version, project)
        shutil.copy2(src, firmware_dir / name)
        shutil.copy2(src, output / name)
        found_files.add(name)
        staged_parts.append({
            "path": f"firmware/{name}",
            "name": name,
            "offset": part["offset"],
            "size": actual_size,
            "sha256": actual_sha,
        })

    if found_files != expected_files:
        raise ValueError(f"Unexpected flash parts set: {sorted(found_files)}")

    app_src = package_dir / "firmware.bin"
    app_size = app_src.stat().st_size
    app_sha = sha256_file(app_src)
    ota_bin_name = f"Mstupid-S31-update-{version}.bin"
    shutil.copy2(app_src, output / "Mstupid-S31-update.bin")
    shutil.copy2(app_src, output / ota_bin_name)

    for extra_name in ("SHA256SUMS.txt", "flash-command.txt", "verification.json", "README-FLASH.txt"):
        extra_src = package_dir / extra_name
        if extra_src.is_file():
            shutil.copy2(extra_src, output / extra_name)

    usb_zip_name = None
    if usb_zip is not None and usb_zip.is_file():
        usb_zip_name = usb_zip.name
        shutil.copy2(usb_zip, output / usb_zip_name)
    else:
        for candidate in sorted(package_dir.parent.glob(f"mstupid-metalio47-{version}-USB.zip")):
            usb_zip_name = candidate.name
            shutil.copy2(candidate, output / usb_zip_name)
            break

    # Primary OTA feed (root)
    ota_notes = f"Mstupid {version} — Lướt trang siêu mượt (~260ms, chạm/vuốt tức thì), vuốt từ dưới lên đóng sách như điện thoại & nút Đóng sách trên thanh công cụ"
    ota_feed_src = package_dir / "mstupid-s31-update.json"
    if ota_feed_src.is_file():
        ota_notes = json.loads(ota_feed_src.read_text(encoding="utf-8")).get("notes", "").strip() or ota_notes

    ota_feed = {
        "schema": 1,
        "version": version,
        "project": project,
        "board": "Metalio-EINK4-Plus-S31",
        "layout": "metalio-s31-dual-5m-v1",
        "minimum_base_version": "0.1.0",
        "url": origin + ota_bin_name,
        "sha256": app_sha,
        "size": app_size,
        "notes": ota_notes[:380],
    }
    (output / "mstupid-s31-update.json").write_text(
        json.dumps(ota_feed, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )

    # Mirror OTA feed under /ota/ (matches default MSTUPID_PORTAL_BASE_URL fallback)
    ota_mirror_dir = output / "ota"
    ota_mirror_dir.mkdir(parents=True, exist_ok=True)
    shutil.copy2(app_src, ota_mirror_dir / ota_bin_name)
    mirror_feed = dict(ota_feed)
    mirror_feed["url"] = origin + "ota/" + ota_bin_name
    (ota_mirror_dir / "mstupid-s31-update.json").write_text(
        json.dumps(mirror_feed, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )

    # Web Flasher manifest consumed by flash/app.js
    web_manifest = {
        "name": "Mstupid",
        "board": "Metalio E-Ink 4 Plus (ESP32-S31)",
        "chipFamily": "ESP32-S31",
        "chipId": 32,
        "project": project,
        "version": version,
        "flashMode": "dio",
        "flashFreq": "80m",
        "flashSize": "16MB",
        "otaUrl": origin + "mstupid-s31-update.json",
        "tfUpdatePath": "Mstupid-S31-update.bin",
        "usbZipPath": usb_zip_name,
        "notes": ota_notes,
        "parts": staged_parts,
    }
    (output / "manifest.json").write_text(
        json.dumps(web_manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )

    file_count = sum(1 for p in output.rglob("*") if p.is_file())
    total_bytes = sum(p.stat().st_size for p in output.rglob("*") if p.is_file())
    print(f"Staged Mstupid Web Flasher + firmware v{version}: {file_count} files, {total_bytes} bytes")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", default=ROOT / "_site")
    parser.add_argument("--package-dir", type=Path, help="Built metalio47 package directory from build_firmware.py")
    parser.add_argument("--usb-zip", type=Path, help="Optional USB zip archive to include for download")
    parser.add_argument("--origin", default=DEFAULT_ORIGIN, help="Public HTTPS base URL (GitHub Pages or custom portal)")
    args = parser.parse_args()
    stage(args.output, args.package_dir, args.usb_zip, args.origin)


if __name__ == "__main__":
    main()
