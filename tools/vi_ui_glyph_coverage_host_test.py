#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 MasterStupid
# SPDX-License-Identifier: Apache-2.0
"""Verify that every Vietnamese UI string on metalio47 renders cleanly with
BeVietnamPro-Medium.ttf (zero missing glyphs) and that no unlocalized CJK UI
strings leaked into metalio47 user-facing sources or upload.html."""

from __future__ import annotations

import codecs
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from board_source_view import select_source  # noqa: E402

BUILTIN_TTF = ROOT / "boards/metalio47/src/main/assets/builtin.ttf"
READING_MD = ROOT / "boards/metalio47/src/main/assets/reading.md"
UPLOAD_HTML = ROOT / "components/read_pico_transfer/upload.html"

VI_ALL_134 = (
    "aàáảãạăằắẳẵặâầấẩẫậđeèéẻẽẹêềếểễệiìíỉĩịoòóỏõọôồốổỗộơờớởỡợuùúủũụưừứửữựyỳýỷỹỵ"
    "AÀÁẢÃẠĂẰẮẲẴẶÂẦẤẨẪẬĐEÈÉẺẼẸÊỀẾỂỄỆIÌÍỈĨỊOÒÓỎÕỌÔỒỐỔỖỘƠỜỚỞỠỢUÙÚỦŨỤƯỪỨỬỮỰYỲÝỶỸỴ"
)

# Files whose metalio47 UI strings must be free of unexpected CJK characters.
UI_CHECK_FILES = [
    "boards/metalio47/src/main/app_main.c",
    "boards/metalio47/src/main/sleep.c",
    "boards/metalio47/src/main/ota_online.c",
    "boards/metalio47/src/main/factory/vcom_setup.c",
    "boards/metalio47/src/main/font/online_font_names.h",
    "main/ui/ui_kit.c",
    "main/ui/ui_nav.c",
    "main/ui/ui_ai_menu.c",
    "main/ui/ui_power_dialog.c",
    "main/ui/ui_pinpad.c",
    "main/ui/ui_online_fonts.c",
    "main/ui/ui_home_clock.c",
    "main/ui/ui_menu.c",
    "main/ui/ui_keyboard.c",
    "main/font/online_font.c",
    "main/font/ttf_font.c",
    "main/factory/debug_panel.c",
    "main/lock_pin_flow.c",
    "main/lock_screen.c",
    "main/book/book_lock_collage.c",
    "main/book/book_source.c",
    "main/book/book_ticket.c",
    "main/ota_update.c",
    "main/apps/app_boot_recovery.c",
    "main/apps/app_dashboard.c",
    "main/apps/app_device_settings.c",
    "main/apps/app_files.c",
    "main/apps/app_image.c",
    "main/apps/app_music.c",
    "main/apps/app_lunar.c",
    "main/apps/vi_lunar.h",
    "main/apps/app_games.c",
    "main/apps/image_lock_menu.inc",
    "main/apps/app_transfer.c",
    "main/apps/book_toc.c",
    "main/apps/app_book.c",
    "components/read_pico_transfer/read_pico_transfer.c",
]

# Parser tokens intentionally preserved in metalio47 so Chinese books/quotes still parse cleanly.
ALLOWED_CJK_LITERALS = {
    "main/apps/app_book.c": {"第", "章", "本章", "章节", "：", "、"},
    "main/apps/app_device_settings.c": {"；"},
}

# Exact standalone sentinel strings rendered as vector shapes (never passed to ttf_font).
VECTOR_ICON_SENTINELS = {
    "main/ui/ui_keyboard.c": {"⇧", "⌫"},
}

STRING_RE = re.compile(r'"((?:\\.|[^"\\])*)"')
CJK_RE = re.compile(r"[\u3000-\u303f\u4e00-\u9fff\uff00-\uffef]")


def load_ttf_cmap(path: Path) -> set[int]:
    data = path.read_bytes()
    num_tables = struct.unpack_from(">H", data, 4)[0]
    cmap_off = None
    for i in range(num_tables):
        rec = 12 + i * 16
        tag = data[rec : rec + 4]
        off = struct.unpack_from(">I", data, rec + 8)[0]
        if tag == b"cmap":
            cmap_off = off
            break
    if cmap_off is None:
        raise ValueError(f"Missing cmap table in {path}")
    num_sub = struct.unpack_from(">H", data, cmap_off + 2)[0]
    codepoints: set[int] = set()
    for i in range(num_sub):
        rec = cmap_off + 4 + i * 8
        sub_off = cmap_off + struct.unpack_from(">I", data, rec + 4)[0]
        fmt = struct.unpack_from(">H", data, sub_off)[0]
        if fmt == 4:
            seg_count = struct.unpack_from(">H", data, sub_off + 6)[0] // 2
            end_off = sub_off + 14
            start_off = end_off + 2 * seg_count + 2
            delta_off = start_off + 2 * seg_count
            range_off = delta_off + 2 * seg_count
            for s in range(seg_count):
                end_c = struct.unpack_from(">H", data, end_off + 2 * s)[0]
                start_c = struct.unpack_from(">H", data, start_off + 2 * s)[0]
                delta = struct.unpack_from(">h", data, delta_off + 2 * s)[0]
                ro = struct.unpack_from(">H", data, range_off + 2 * s)[0]
                if start_c == 0xFFFF and end_c == 0xFFFF:
                    continue
                for cp in range(start_c, end_c + 1):
                    if ro == 0:
                        gid = (cp + delta) & 0xFFFF
                    else:
                        glyph_addr = range_off + 2 * s + ro + 2 * (cp - start_c)
                        gid = struct.unpack_from(">H", data, glyph_addr)[0]
                        if gid != 0:
                            gid = (gid + delta) & 0xFFFF
                    if gid != 0:
                        codepoints.add(cp)
        elif fmt == 12:
            n_groups = struct.unpack_from(">I", data, sub_off + 12)[0]
            for g in range(n_groups):
                g_off = sub_off + 16 + g * 12
                start_c, end_c, start_g = struct.unpack_from(">III", data, g_off)
                if start_g != 0 or end_c > start_c:
                    for cp in range(start_c, end_c + 1):
                        if start_g + (cp - start_c) != 0:
                            codepoints.add(cp)
    return codepoints


def strip_c_comments(text: str) -> str:
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '"' or c == "'":
            quote = c
            out.append(c)
            i += 1
            while i < n:
                ch = text[i]
                out.append(ch)
                i += 1
                if ch == "\\" and i < n:
                    out.append(text[i])
                    i += 1
                elif ch == quote:
                    break
        elif c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def decode_c_literal(raw: str) -> str:
    # Handle C hex/octal/basic escapes without choking on UTF-8 bytes already decoded.
    def repl(m: re.Match[str]) -> str:
        seq = m.group(0)
        simple = {
            r"\n": "\n",
            r"\r": "\r",
            r"\t": "\t",
            r"\\": "\\",
            r'\"': '"',
            r"\'": "'",
            r"\0": "\0",
        }
        if seq in simple:
            return simple[seq]
        if seq.startswith(r"\x"):
            return chr(int(seq[2:], 16))
        if seq.startswith(r"\u") or seq.startswith(r"\U"):
            return codecs.decode(seq, "unicode_escape")
        return seq

    return re.sub(r'\\(?:x[0-9A-Fa-f]{2}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8}|[nrt\\"\'0])', repl, raw)


def expand_vi_macro(code: str) -> str:
    """Replace VI(first_arg, second_arg) calls with first_arg (metalio47 branch)."""
    out: list[str] = []
    i = 0
    n = len(code)
    while i < n:
        if (
            code[i : i + 3] == "VI("
            and (i == 0 or not (code[i - 1].isalnum() or code[i - 1] == "_"))
        ):
            j = i + 3
            depth = 1
            in_str = False
            split_idx = -1
            while j < n and depth > 0:
                ch = code[j]
                if in_str:
                    if ch == "\\" and j + 1 < n:
                        j += 2
                        continue
                    if ch == '"':
                        in_str = False
                else:
                    if ch == '"':
                        in_str = True
                    elif ch == "(":
                        depth += 1
                    elif ch == ")":
                        depth -= 1
                        if depth == 0:
                            break
                    elif ch == "," and depth == 1 and split_idx < 0:
                        split_idx = j
                j += 1
            if depth == 0 and split_idx > 0:
                first_arg = code[i + 3 : split_idx].strip()
                out.append(first_arg)
                i = j + 1
                continue
        out.append(code[i])
        i += 1
    return "".join(out)


def check_glyphs(text: str, cmap: set[int], label: str, errors: list[str]) -> None:
    missing: set[str] = set()
    for ch in text:
        cp = ord(ch)
        if cp < 0x20 or cp == 0x7F:
            continue
        if cp not in cmap:
            missing.add(f"{ch!r} (U+{cp:04X})")
    if missing:
        errors.append(f"{label}: missing glyphs in builtin.ttf -> {', '.join(sorted(missing))}")


def main() -> int:
    errors: list[str] = []
    if not BUILTIN_TTF.is_file():
        print(f"FAIL: missing {BUILTIN_TTF}")
        return 1
    cmap = load_ttf_cmap(BUILTIN_TTF)

    # 1. Verify all 134 Vietnamese letters + printable ASCII exist in BeVietnamPro-Medium.ttf.
    check_glyphs(VI_ALL_134, cmap, "VI_ALL_134", errors)
    ascii_chars = "".join(chr(c) for c in range(0x20, 0x7F))
    check_glyphs(ascii_chars, cmap, "ASCII_PRINTABLE", errors)

    # 2. Verify reading.md glyphs.
    if not READING_MD.is_file():
        errors.append(f"Missing {READING_MD.relative_to(ROOT)}")
    else:
        check_glyphs(READING_MD.read_text(encoding="utf-8"), cmap, str(READING_MD.relative_to(ROOT)), errors)

    # 3. Verify metalio47 UI files: expand VI() -> Vietnamese, strip comments, check glyphs & CJK.
    checked_literals = 0
    for rel in UI_CHECK_FILES:
        path = ROOT / rel
        if not path.is_file():
            errors.append(f"Missing expected UI file: {rel}")
            continue
        raw = path.read_text(encoding="utf-8")
        if not rel.startswith("boards/"):
            selected = select_source(raw, "metalio47")
        else:
            selected = raw
        no_comments = strip_c_comments(selected)
        expanded = expand_vi_macro(no_comments)
        allowed_cjk = ALLOWED_CJK_LITERALS.get(rel, set())
        allowed_icons = VECTOR_ICON_SENTINELS.get(rel, set())
        for m in STRING_RE.finditer(expanded):
            val = decode_c_literal(m.group(1))
            checked_literals += 1
            if val in allowed_cjk or val in allowed_icons:
                continue
            if CJK_RE.search(val):
                errors.append(f"{rel}: unexpected CJK literal on metalio47 -> {val!r}")
                continue
            # Only check non-ASCII or user-visible text; ASCII is already verified in cmap.
            if any(ord(ch) >= 0x80 for ch in val):
                check_glyphs(val, cmap, f"{rel} literal {val!r}", errors)

    # 4. Verify upload.html has no CJK outside HTML comments.
    if UPLOAD_HTML.is_file():
        html = re.sub(r"<!--[\s\S]*?-->", "", UPLOAD_HTML.read_text(encoding="utf-8"))
        cjk_hits = CJK_RE.findall(html)
        if cjk_hits:
            errors.append(f"{UPLOAD_HTML.relative_to(ROOT)}: remaining CJK characters -> {''.join(cjk_hits[:20])!r}")

    if errors:
        for err in errors:
            print(f"FAIL: {err}")
        return 1

    print(
        f"PASS: BeVietnamPro-Medium.ttf covers {len(cmap)} glyphs (134/134 Vietnamese), "
        f"{checked_literals} metalio47 literals + reading.md + upload.html verified with 0 missing glyphs and 0 stray CJK"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
