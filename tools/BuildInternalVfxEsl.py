#!/usr/bin/env python3
"""Deterministic builder for ShadowsInTheDarkness.esl (internal Shadow Blink VFX only).

Produces a minimal ESL-flagged light plugin (0 ESP slots, master: Skyrim.esm only)
containing strictly 3 records:
  - ARTO 0x01000800 SITD_BlinkSummonArt    -> ShadowsInTheDarkness\\ApparitionArtSummonFXB.nif
  - IMAD 0x01000801 SITD_BlinkWarpInImod   -> exact curve payload from _PU_ApparateAImod
  - IMAD 0x01000802 SITD_BlinkWarpOutImod  -> exact curve payload from _PU_ApparateBImod

Also extracts meshes/ShadowsInTheDarkness/ApparitionArtSummonFXB.nif from the local
Wizarding Traversal Magic BSA if the NIF is not yet present in the repository.
"""

from __future__ import annotations

import base64
import pathlib
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
ESL_OUT = ROOT / "ShadowsInTheDarkness.esl"
NIF_OUT = ROOT / "meshes" / "ShadowsInTheDarkness" / "ApparitionArtSummonFXB.nif"
WTM_BSA = pathlib.Path(
    r"D:\Games\stb\[F9] Mod Organizer\mods\Wizarding Traversal Magic\WizardingTraversal.bsa"
)

# Exact non-EDID subrecords (DNAM..TIAD, 1788 bytes each) from WizardingTraversal.esl
# 0x0500081D (_PU_ApparateAImod) and 0x0500081E (_PU_ApparateBImod).
IMAD_IN_SUBRECORDS_B64 = (
    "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"
)

IMAD_OUT_SUBRECORDS_B64 = (
    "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"
)


def make_subrecord(sig: bytes, data: bytes) -> bytes:
    assert len(sig) == 4
    return sig + struct.pack("<H", len(data)) + data


def make_record(sig: bytes, form_id: int, subrecords: bytes, flags: int = 0, form_version: int = 44) -> bytes:
    assert len(sig) == 4
    header = struct.pack("<4sIIIIHH", sig, len(subrecords), flags, form_id, 0, form_version, 0)
    return header + subrecords


def make_grup(label: bytes, payload: bytes, group_type: int = 0) -> bytes:
    assert len(label) == 4
    header = struct.pack("<4sI4sIHHHH", b"GRUP", 24 + len(payload), label, group_type, 0, 0, 0, 0)
    return header + payload


def extract_nif_if_needed() -> None:
    if NIF_OUT.exists():
        head = NIF_OUT.read_bytes()[:20]
        if not head.startswith(b"Gamebryo File Format"):
            raise RuntimeError(f"Existing NIF '{NIF_OUT}' has unexpected header: {head!r}")
        print(f"NIF already present and valid: {NIF_OUT} ({NIF_OUT.stat().st_size} bytes)")
        return

    if not WTM_BSA.exists():
        raise FileNotFoundError(f"Source BSA not found and NIF missing: {WTM_BSA}")

    bsa = WTM_BSA.read_bytes()
    magic, ver, folder_off, arch_flags, folder_cnt, _file_cnt, _tfnl, tfil, _fflags = struct.unpack_from(
        "<4sIIIIIIII", bsa, 0
    )
    if magic != b"BSA\x00" or ver != 105:
        raise RuntimeError(f"Unexpected BSA format: magic={magic!r}, version={ver}")

    folders = [struct.unpack_from("<QIIQ", bsa, folder_off + i * 24) for i in range(folder_cnt)]
    pos = folder_off + folder_cnt * 24
    entries: list[tuple[str, str, int, int]] = []
    raw_entries: list[tuple[str, int, int]] = []
    for _h, cnt, _unk, _off in folders:
        flen = bsa[pos]
        dname = bsa[pos + 1 : pos + 1 + flen].rstrip(b"\x00").decode("latin1")
        pos += 1 + flen
        for _ in range(cnt):
            _fh, fsz, foff = struct.unpack_from("<QII", bsa, pos)
            pos += 16
            raw_entries.append((dname, fsz, foff))

    fnames = bsa[pos : pos + tfil].split(b"\x00")
    for idx, (dname, fsz, foff) in enumerate(raw_entries):
        entries.append((dname, fnames[idx].decode("latin1"), fsz, foff))

    target = None
    for dname, fname, fsz, foff in entries:
        if dname.lower() == r"meshes\poofer" and fname.lower() == "apparitionartsummonfxb.nif":
            target = (fsz, foff)
            break

    if target is None:
        raise RuntimeError("apparitionartsummonfxb.nif not found inside WizardingTraversal.bsa")

    fsz, foff = target
    compressed = bool(fsz & 0x40000000) or bool(arch_flags & 0x4)
    if compressed:
        raise RuntimeError("Unexpected compressed entry for apparitionartsummonfxb.nif")
    size = fsz & 0x3FFFFFFF
    blob = bsa[foff : foff + size]
    if arch_flags & 0x100:
        nlen = blob[0]
        blob = blob[1 + nlen :]

    if not blob.startswith(b"Gamebryo File Format"):
        raise RuntimeError(f"Extracted NIF has invalid header: {blob[:24]!r}")

    NIF_OUT.parent.mkdir(parents=True, exist_ok=True)
    NIF_OUT.write_bytes(blob)
    print(f"Extracted NIF: {NIF_OUT} ({len(blob)} bytes)")


def build_esl() -> None:
    imad_in_body = base64.b64decode(IMAD_IN_SUBRECORDS_B64)
    imad_out_body = base64.b64decode(IMAD_OUT_SUBRECORDS_B64)

    # 1 master (Skyrim.esm = 0x00) -> all newly defined records in this ESL MUST use index 0x01.
    tes4_subs = (
        make_subrecord(b"HEDR", struct.pack("<fII", 1.70, 5, 0x0803))
        + make_subrecord(b"CNAM", b"Sequoia\x00")
        + make_subrecord(b"SNAM", b"ShadowsInTheDarkness internal Shadow Blink VFX\x00")
        + make_subrecord(b"MAST", b"Skyrim.esm\x00")
        + make_subrecord(b"DATA", b"\x00" * 8)
    )
    tes4_rec = make_record(b"TES4", 0x00000000, tes4_subs, flags=0x00000200, form_version=44)

    arto_subs = (
        make_subrecord(b"EDID", b"SITD_BlinkSummonArt\x00")
        + make_subrecord(b"OBND", b"\x00" * 12)
        + make_subrecord(b"MODL", b"ShadowsInTheDarkness\\ApparitionArtSummonFXB.nif\x00")
        + make_subrecord(b"MODT", struct.pack("<III", 2, 0, 0))
        + make_subrecord(b"DNAM", struct.pack("<I", 1))
    )
    arto_rec = make_record(b"ARTO", 0x01000800, arto_subs, flags=0, form_version=44)
    arto_grup = make_grup(b"ARTO", arto_rec)

    imad_in_rec = make_record(
        b"IMAD",
        0x01000801,
        make_subrecord(b"EDID", b"SITD_BlinkWarpInImod\x00") + imad_in_body,
        flags=0,
        form_version=44,
    )
    imad_out_rec = make_record(
        b"IMAD",
        0x01000802,
        make_subrecord(b"EDID", b"SITD_BlinkWarpOutImod\x00") + imad_out_body,
        flags=0,
        form_version=44,
    )
    imad_grup = make_grup(b"IMAD", imad_in_rec + imad_out_rec)

    esl_bytes = tes4_rec + arto_grup + imad_grup
    ESL_OUT.write_bytes(esl_bytes)
    print(f"Generated ESL: {ESL_OUT} ({len(esl_bytes)} bytes, 3 records)")


def main() -> int:
    extract_nif_if_needed()
    build_esl()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
