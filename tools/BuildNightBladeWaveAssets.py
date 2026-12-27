#!/usr/bin/env python3
"""Deterministic builder for Black Bloodskal NightBlade wave assets.

Extracts vanilla Skyrim SE Bloodskal Blade horizontal wave assets from the local
Skyrim - Meshes0.bsa and Skyrim - Textures4.bsa and emits 3 self-contained files:
  - textures/ShadowsInTheDarkness/GradShadowWave.dds  (black ink -> deep void -> obsidian)
  - textures/ShadowsInTheDarkness/GradShadowEdge.dds  (black ends -> ash-silver hairline)
  - meshes/ShadowsInTheDarkness/NightBladeWave.nif    (recolored SSE BSTriShape wave, alpha blend, 0.50s)

Uses Python standard library only (pure LF, UTF-8 without BOM).
"""

from __future__ import annotations

import pathlib
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DATA_DIR = pathlib.Path(r"D:\Games\stb\Data")
MESHES_BSA = DATA_DIR / "Skyrim - Meshes0.bsa"
TEXTURES_BSA = DATA_DIR / "Skyrim - Textures4.bsa"

MESH_OUT = ROOT / "meshes" / "ShadowsInTheDarkness" / "NightBladeWave.nif"
TEX_WAVE_OUT = ROOT / "textures" / "ShadowsInTheDarkness" / "GradShadowWave.dds"
TEX_EDGE_OUT = ROOT / "textures" / "ShadowsInTheDarkness" / "GradShadowEdge.dds"

GRAD_WAVE_PATH = "textures\\ShadowsInTheDarkness\\GradShadowWave.dds"
GRAD_EDGE_PATH = "textures\\ShadowsInTheDarkness\\GradShadowEdge.dds"

CONTROLLER_TYPES = {
    "NiTransformController",
    "BSLightingShaderPropertyFloatController",
    "BSEffectShaderPropertyColorController",
    "BSEffectShaderPropertyFloatController",
}

ALPHA_BLEND_SRC_ALPHA_INV_SRC_ALPHA = 0x10ED  # blend=1, src=6 (kSrcAlpha), dst=7 (kInvSrcAlpha), test=0, kGreater=4


def lz4_block(src: bytes) -> bytes:
    out = bytearray()
    i = 0
    n = len(src)
    while i < n:
        token = src[i]
        i += 1
        lit_len = token >> 4
        if lit_len == 15:
            while True:
                b = src[i]
                i += 1
                lit_len += b
                if b != 255:
                    break
        out.extend(src[i : i + lit_len])
        i += lit_len
        if i >= n:
            break
        off = src[i] | (src[i + 1] << 8)
        i += 2
        m_len = (token & 0xF) + 4
        if (token & 0xF) == 15:
            while True:
                b = src[i]
                i += 1
                m_len += b
                if b != 255:
                    break
        start = len(out) - off
        for k in range(m_len):
            out.append(out[start + k])
    return bytes(out)


def lz4_frame(src: bytes) -> bytes:
    if src[:4] != b"\x04\x22\x4d\x18":
        raise RuntimeError(f"Unexpected LZ4 frame magic: {src[:4].hex()}")
    flg = src[4]
    p = 6 + (8 if (flg & 0x08) else 0) + 1
    out = bytearray()
    while p < len(src):
        bsz = struct.unpack_from("<I", src, p)[0]
        p += 4
        if bsz == 0:
            break
        uncomp = bool(bsz & 0x80000000)
        bsz &= 0x7FFFFFFF
        chunk = src[p : p + bsz]
        p += bsz
        if flg & 0x10:
            p += 4
        out.extend(chunk if uncomp else lz4_block(chunk))
    return bytes(out)


def extract_bsa_file(bsa_path: pathlib.Path, target_folder: str, target_name: str) -> bytes:
    raw = bsa_path.read_bytes()
    magic, ver, foff, arch_flags, fcnt, _filecnt, _tfnl, tfil, _fflags = struct.unpack_from(
        "<4sIIIIIIII", raw, 0
    )
    if magic != b"BSA\x00" or ver != 105:
        raise RuntimeError(f"Unsupported BSA format in {bsa_path}: magic={magic!r} ver={ver}")

    folders = [struct.unpack_from("<QIIQ", raw, foff + i * 24) for i in range(fcnt)]
    pos = foff + fcnt * 24
    recs: list[tuple[str, int, int]] = []
    for _h, cnt, _unk, _off in folders:
        flen = raw[pos]
        dname = raw[pos + 1 : pos + 1 + flen].rstrip(b"\x00").decode("latin1")
        pos += 1 + flen
        for _ in range(cnt):
            _fh, fsz, fo = struct.unpack_from("<QII", raw, pos)
            pos += 16
            recs.append((dname, fsz, fo))

    fnames = raw[pos : pos + tfil].split(b"\x00")
    tf = target_folder.lower()
    tn = target_name.lower()
    for idx, (dn, fsz, fo) in enumerate(recs):
        fn = fnames[idx].decode("latin1")
        if dn.lower() == tf and fn.lower() == tn:
            comp = bool(fsz & 0x40000000) ^ bool(arch_flags & 0x4)
            sz = fsz & 0x3FFFFFFF
            blob = raw[fo : fo + sz]
            if arch_flags & 0x100:
                blob = blob[1 + blob[0] :]
            if comp:
                expected_len = struct.unpack_from("<I", blob, 0)[0]
                blob = lz4_frame(blob[4:])
                if len(blob) != expected_len:
                    raise RuntimeError(
                        f"Decompressed size mismatch for {target_name}: {len(blob)} != {expected_len}"
                    )
            return blob
    raise FileNotFoundError(f"{target_folder}\\{target_name} not found in {bsa_path}")


def pack_rgb565(r: int, g: int, b: int) -> int:
    r5 = max(0, min(31, int(round(r * 31 / 255))))
    g6 = max(0, min(63, int(round(g * 63 / 255))))
    b5 = max(0, min(31, int(round(b * 31 / 255))))
    return (r5 << 11) | (g6 << 5) | b5


def unpack_rgb565(c: int) -> tuple[int, int, int]:
    r = ((c >> 11) & 31) * 255 // 31
    g = ((c >> 5) & 63) * 255 // 63
    b = (c & 31) * 255 // 31
    return r, g, b


def lerp_rgb(a: tuple[int, int, int], b: tuple[int, int, int], t: float) -> tuple[int, int, int]:
    tc = max(0.0, min(1.0, t))
    return (
        int(round(a[0] + (b[0] - a[0]) * tc)),
        int(round(a[1] + (b[1] - a[1]) * tc)),
        int(round(a[2] + (b[2] - a[2]) * tc)),
    )


def recolor_gradient_dxt5(src_dds: bytes, mode: str) -> bytes:
    magic, hdr_sz, _flags, h, w, _pitch, _depth, mips = struct.unpack_from("<4sIIIIIII", src_dds, 0)
    if magic != b"DDS " or hdr_sz != 124:
        raise RuntimeError(f"Invalid DDS header: magic={magic!r} hdr_sz={hdr_sz}")
    fourcc = src_dds[84:88]
    if fourcc != b"DXT5":
        raise RuntimeError(f"Expected DXT5 DDS, got {fourcc!r}")

    out = bytearray(src_dds)
    off = 128
    mw, mh = w, h
    for _mip in range(max(1, mips)):
        bw = max(1, (mw + 3) // 4)
        bh = max(1, (mh + 3) // 4)
        for by in range(bh):
            for bx in range(bw):
                blk_off = off + (by * bw + bx) * 16
                # Bytes 0..7 are the DXT5 alpha block: preserve byte-for-byte!
                if mode == "wave":
                    u = bx / max(1, bw - 1)
                    if u <= 0.65:
                        col = lerp_rgb((2, 2, 4), (6, 5, 10), u / 0.65)
                    else:
                        col = lerp_rgb((6, 5, 10), (26, 24, 34), (u - 0.65) / 0.35)
                elif mode == "edge":
                    c0_orig = struct.unpack_from("<H", src_dds, blk_off + 8)[0]
                    r0, g0, b0 = unpack_rgb565(c0_orig)
                    lum = (0.299 * r0 + 0.587 * g0 + 0.114 * b0) / 255.0
                    col = lerp_rgb((2, 2, 4), (68, 72, 90), lum)
                else:
                    raise ValueError(f"Unknown gradient mode: {mode}")

                c0 = pack_rgb565(*col)
                c1 = pack_rgb565(2, 2, 4)
                struct.pack_into("<HHI", out, blk_off + 8, c0, c1, 0)
        off += bw * bh * 16
        mw = max(1, mw // 2)
        mh = max(1, mh // 2)

    if off != len(src_dds):
        raise RuntimeError(f"DXT5 payload size mismatch: parsed {off} != {len(src_dds)}")
    return bytes(out)


def parse_nif(data: bytes) -> dict:
    nl = data.index(b"\n")
    header_line = data[:nl]
    pos = nl + 1
    ver, endian, uver, nblocks, uver2 = struct.unpack_from("<IBIII", data, pos)
    pos += 17

    export_strings = []
    for _ in range(3):
        sl = data[pos]
        export_strings.append(data[pos : pos + 1 + sl])
        pos += 1 + sl

    ntypes = struct.unpack_from("<H", data, pos)[0]
    pos += 2
    types: list[str] = []
    for _ in range(ntypes):
        tl = struct.unpack_from("<I", data, pos)[0]
        pos += 4
        types.append(data[pos : pos + tl].decode("latin1"))
        pos += tl

    btype_idx = list(struct.unpack_from(f"<{nblocks}H", data, pos))
    pos += 2 * nblocks
    bsizes = list(struct.unpack_from(f"<{nblocks}I", data, pos))
    pos += 4 * nblocks

    nstrings, maxstr = struct.unpack_from("<II", data, pos)
    pos += 8
    strings: list[bytes] = []
    for _ in range(nstrings):
        sl = struct.unpack_from("<I", data, pos)[0]
        pos += 4
        strings.append(data[pos : pos + sl])
        pos += sl

    ngroups = struct.unpack_from("<I", data, pos)[0]
    pos += 4
    groups = data[pos : pos + 4 * ngroups]
    pos += 4 * ngroups

    blocks: list[bytes] = []
    for sz in bsizes:
        blocks.append(data[pos : pos + sz])
        pos += sz

    footer = data[pos:]
    if len(footer) != 8:
        raise RuntimeError(f"Unexpected NIF footer length {len(footer)} (expected 8)")

    return {
        "header_line": header_line,
        "ver": ver,
        "endian": endian,
        "uver": uver,
        "uver2": uver2,
        "export_strings": export_strings,
        "types": types,
        "btype_idx": btype_idx,
        "strings": strings,
        "maxstr": maxstr,
        "groups": groups,
        "blocks": blocks,
        "footer": footer,
    }


def serialize_nif(nif: dict) -> bytes:
    out = bytearray()
    out.extend(nif["header_line"])
    out.extend(b"\n")
    nblocks = len(nif["blocks"])
    out.extend(struct.pack("<IBIII", nif["ver"], nif["endian"], nif["uver"], nblocks, nif["uver2"]))
    for es in nif["export_strings"]:
        out.extend(es)
    types = nif["types"]
    out.extend(struct.pack("<H", len(types)))
    for t in types:
        tb = t.encode("latin1")
        out.extend(struct.pack("<I", len(tb)))
        out.extend(tb)
    out.extend(struct.pack(f"<{nblocks}H", *nif["btype_idx"]))
    out.extend(struct.pack(f"<{nblocks}I", *(len(b) for b in nif["blocks"])))
    strings = nif["strings"]
    maxstr = max((len(s) for s in strings), default=0)
    out.extend(struct.pack("<II", len(strings), maxstr))
    for s in strings:
        out.extend(struct.pack("<I", len(s)))
        out.extend(s)
    ngroups = len(nif["groups"]) // 4
    out.extend(struct.pack("<I", ngroups))
    out.extend(nif["groups"])
    for b in nif["blocks"]:
        out.extend(b)
    out.extend(nif["footer"])
    return bytes(out)


def read_effect_shader_fields(blk: bytes) -> tuple[int, int, str, float, str]:
    p = 0
    _name_i, nextra = struct.unpack_from("<iI", blk, p)
    p += 8 + 4 * nextra
    p += 12  # ctrl, sf1, sf2
    p += 16  # uvOff, uvScale
    slen = struct.unpack_from("<I", blk, p)[0]
    p += 4
    src_tex = blk[p : p + slen].decode("latin1")
    p += slen
    p += 4 + 16  # clamp/light/env/unk + falloff
    p += 16  # baseCol
    mult_off = p
    base_mult = struct.unpack_from("<f", blk, mult_off)[0]
    p += 8  # baseMult + softFalloff
    grey_off = p
    glen = struct.unpack_from("<I", blk, p)[0]
    p += 4
    grey_tex = blk[p : p + glen].decode("latin1")
    return mult_off, grey_off, src_tex, base_mult, grey_tex


def patch_effect_shader(blk: bytes, new_grey_tex: str, new_mult: float | None = None) -> bytes:
    mult_off, grey_off, _src_tex, _old_mult, old_grey = read_effect_shader_fields(blk)
    old_glen = len(old_grey)
    buf = bytearray(blk)
    if new_mult is not None:
        struct.pack_into("<f", buf, mult_off, new_mult)
    new_gb = new_grey_tex.encode("latin1")
    tail = bytes(buf[grey_off + 4 + old_glen :])
    return bytes(buf[:grey_off]) + struct.pack("<I", len(new_gb)) + new_gb + tail


def patch_alpha_property(blk: bytes, new_flags: int) -> bytes:
    buf = bytearray(blk)
    _name_i, nextra = struct.unpack_from("<iI", buf, 0)
    flag_off = 8 + 4 * nextra + 4  # ctrl(4)
    struct.pack_into("<H", buf, flag_off, new_flags)
    return bytes(buf)


def read_alpha_flags(blk: bytes) -> int:
    _name_i, nextra = struct.unpack_from("<iI", blk, 0)
    flag_off = 8 + 4 * nextra + 4
    return struct.unpack_from("<H", blk, flag_off)[0]


def patch_transform_data(
    blk: bytes,
    trans_keys: list[tuple[float, float, float, float]],
    scale_keys: list[tuple[float, float]] | None = None,
) -> bytes:
    buf = bytearray(blk)
    q = 0
    nr = struct.unpack_from("<I", buf, q)[0]
    q += 4
    if nr != 0:
        rtype = struct.unpack_from("<I", buf, q)[0]
        q += 4
        if rtype != 4:
            raise RuntimeError(f"Unsupported rotation key type {rtype}")
        for _axis in range(3):
            ak, at = struct.unpack_from("<II", buf, q)
            q += 8
            if at == 1:
                q += ak * 8
            elif at == 2:
                q += ak * 16
            else:
                raise RuntimeError(f"Unsupported Euler axis key type {at}")

    tk, tt = struct.unpack_from("<II", buf, q)
    q += 8
    if tt != 1 or tk != len(trans_keys):
        raise RuntimeError(f"Unexpected trans keys layout: count={tk} type={tt}")
    for tm, x, y, z in trans_keys:
        struct.pack_into("<4f", buf, q, tm, x, y, z)
        q += 16

    if scale_keys is not None:
        sk, st = struct.unpack_from("<II", buf, q)
        q += 8
        if st != 1 or sk != len(scale_keys):
            raise RuntimeError(f"Unexpected scale keys layout: count={sk} type={st}")
        for tm, s in scale_keys:
            struct.pack_into("<2f", buf, q, tm, s)
            q += 8

    return bytes(buf)


def build_nightblade_wave_nif(src_nif_bytes: bytes) -> bytes:
    nif = parse_nif(src_nif_bytes)
    types = nif["types"]
    btype_idx = nif["btype_idx"]
    blocks = nif["blocks"]

    if nif["uver"] != 12 or nif["uver2"] != 100 or len(blocks) != 64:
        raise RuntimeError(
            f"Unexpected source Bloodskal NIF format: uver={nif['uver']} uver2={nif['uver2']} blocks={len(blocks)}"
        )

    # 1. Recolor the 4 BSEffectShaderProperty layers to obsidian shadow gradients.
    blocks[16] = patch_effect_shader(blocks[16], GRAD_EDGE_PATH, new_mult=1.8)
    blocks[28] = patch_effect_shader(blocks[28], GRAD_WAVE_PATH, new_mult=1.0)
    blocks[43] = patch_effect_shader(blocks[43], GRAD_WAVE_PATH, new_mult=1.0)
    blocks[56] = patch_effect_shader(blocks[56], GRAD_WAVE_PATH, new_mult=1.0)

    # 2. Switch all 4 NiAlphaProperty blocks from additive (0x100D) to standard alpha blend (0x10ED)
    #    so black shadow ink paints darkness cleanly instead of becoming invisible.
    for alpha_idx in (26, 41, 50, 63):
        if types[btype_idx[alpha_idx]] != "NiAlphaProperty":
            raise RuntimeError(f"Block {alpha_idx} is not NiAlphaProperty")
        blocks[alpha_idx] = patch_alpha_property(blocks[alpha_idx], ALPHA_BLEND_SRC_ALPHA_INV_SRC_ALPHA)

    # 3. Tune flight distance (~3.7m) and expansion width (1.5x -> 5.8x) to match 3.5m / 115 deg cleave.
    if types[btype_idx[5]] != "NiTransformData" or types[btype_idx[54]] != "NiTransformData":
        raise RuntimeError("Expected NiTransformData at blocks [5] and [54]")
    blocks[5] = patch_transform_data(
        blocks[5],
        trans_keys=[(0.0, 0.0, 15.0, 0.8), (1.0, 0.0, 260.0, 0.8)],
        scale_keys=[(0.0, 1.5), (1.0, 5.8)],
    )
    blocks[54] = patch_transform_data(
        blocks[54],
        trans_keys=[(0.0, 0.0, 15.0, -1.5), (1.0, 0.0, 260.0, -1.5)],
        scale_keys=None,
    )

    # 4. Double frequency on all controllers (1.0 -> 2.0) for a crisp 0.50s wave lifetime.
    ctrl_count = 0
    for i, blk in enumerate(blocks):
        if types[btype_idx[i]] in CONTROLLER_TYPES:
            old_freq = struct.unpack_from("<f", blk, 6)[0]
            if not (0.99 <= old_freq <= 1.01):
                raise RuntimeError(f"Unexpected controller frequency {old_freq} on block [{i}]")
            buf = bytearray(blk)
            struct.pack_into("<f", buf, 6, 2.0)
            blocks[i] = bytes(buf)
            ctrl_count += 1
    if ctrl_count == 0:
        raise RuntimeError("No controllers updated in NightBladeWave.nif")

    return serialize_nif(nif)


def verify_outputs(
    src_wave_dds_len: int,
    src_edge_dds_len: int,
) -> None:
    wave_bytes = TEX_WAVE_OUT.read_bytes()
    edge_bytes = TEX_EDGE_OUT.read_bytes()
    if len(wave_bytes) != src_wave_dds_len:
        raise RuntimeError(f"GradShadowWave.dds size mismatch: {len(wave_bytes)} != {src_wave_dds_len}")
    if len(edge_bytes) != src_edge_dds_len:
        raise RuntimeError(f"GradShadowEdge.dds size mismatch: {len(edge_bytes)} != {src_edge_dds_len}")

    nif_bytes = MESH_OUT.read_bytes()
    parsed = parse_nif(nif_bytes)
    re_ser = serialize_nif(parsed)
    if re_ser != nif_bytes:
        raise RuntimeError("NightBladeWave.nif failed round-trip serialization verification")

    types = parsed["types"]
    btype_idx = parsed["btype_idx"]
    blocks = parsed["blocks"]

    alpha_checked = 0
    shader_checked = 0
    ctrl_checked = 0
    for i, blk in enumerate(blocks):
        t = types[btype_idx[i]]
        if t == "NiAlphaProperty":
            fl = read_alpha_flags(blk)
            if fl != ALPHA_BLEND_SRC_ALPHA_INV_SRC_ALPHA:
                raise RuntimeError(f"Block [{i}] NiAlphaProperty flags=0x{fl:04X}, expected 0x10ED")
            alpha_checked += 1
        elif t == "BSEffectShaderProperty":
            _mo, _go, _src, mult, grey = read_effect_shader_fields(blk)
            if not grey.startswith("textures\\ShadowsInTheDarkness\\"):
                raise RuntimeError(f"Block [{i}] unexpected greyscaleTexture={grey!r}")
            if i == 16 and abs(mult - 1.8) > 1e-4:
                raise RuntimeError(f"Block [16] unexpected baseColorMult={mult}")
            shader_checked += 1
        elif t in CONTROLLER_TYPES:
            freq = struct.unpack_from("<f", blk, 6)[0]
            if abs(freq - 2.0) > 1e-4:
                raise RuntimeError(f"Block [{i}] unexpected frequency={freq}")
            ctrl_checked += 1

    if alpha_checked != 4 or shader_checked != 4 or ctrl_checked < 12:
        raise RuntimeError(
            f"Verification counts unexpected: alpha={alpha_checked}, shader={shader_checked}, ctrl={ctrl_checked}"
        )


def main() -> int:
    src_nif = extract_bsa_file(MESHES_BSA, r"meshes\dlc02\magic", "dlc2bloodskalprojhorz.nif")
    src_wave_dds = extract_bsa_file(TEXTURES_BSA, r"textures\effects\gradients", "gradillusiondark01.dds")
    src_edge_dds = extract_bsa_file(TEXTURES_BSA, r"textures\effects\gradients", "gradturnundedge.dds")

    out_wave_dds = recolor_gradient_dxt5(src_wave_dds, "wave")
    out_edge_dds = recolor_gradient_dxt5(src_edge_dds, "edge")
    out_nif = build_nightblade_wave_nif(src_nif)

    MESH_OUT.parent.mkdir(parents=True, exist_ok=True)
    TEX_WAVE_OUT.parent.mkdir(parents=True, exist_ok=True)

    MESH_OUT.write_bytes(out_nif)
    TEX_WAVE_OUT.write_bytes(out_wave_dds)
    TEX_EDGE_OUT.write_bytes(out_edge_dds)

    verify_outputs(len(src_wave_dds), len(src_edge_dds))

    print(f"Generated {MESH_OUT.relative_to(ROOT)} ({len(out_nif)} bytes)")
    print(f"Generated {TEX_WAVE_OUT.relative_to(ROOT)} ({len(out_wave_dds)} bytes)")
    print(f"Generated {TEX_EDGE_OUT.relative_to(ROOT)} ({len(out_edge_dds)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
