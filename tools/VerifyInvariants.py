#!/usr/bin/env python3
"""Fast architectural & contract invariant checker for ShadowsInTheDarkness (< 0.2s, stdlib only).

Checks:
  1. domain_purity   : src/domain/ has zero Skyrim/SKSE/WinAPI/ImGui/D3D11 dependencies.
  2. abi_purity      : include/ShadowsInTheDarknessAPI.h has zero CommonLibSSE/internal/STL ABI container types.
  3. papyrus_sync    : scripts/Source/ShadowsInTheDarkness.psc native functions match src/Plugin.cpp bindings,
                       and scripts/ShadowsInTheDarkness.pex exists & is not older than .psc.
  4. ini_sync        : every key in config/ShadowsInTheDarkness.ini is handled in OpenStealthConfig.cpp.
  5. encoding_hygiene: no UTF-8 BOMs, no mixed CRLF+LF, and ASCII-safe .ps1 for Windows PS 5.1.
"""

from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def fail(errors: list[str], check: str, message: str) -> None:
    errors.append(f"[{check}] {message}")


def check_domain_purity(errors: list[str]) -> None:
    forbidden = re.compile(
        r'#\s*include\s*[<"](?:RE/|SKSE/|REL/|PCH\.h|Windows\.h|windows\.h|imgui|d3d11|dxgi|SKSEMenuFramework)',
    )
    domain_dir = ROOT / "src" / "domain"
    for p in sorted(domain_dir.glob("*")):
        if p.suffix not in {".h", ".hpp", ".cpp"}:
            continue
        text = p.read_text(encoding="utf-8")
        for idx, line in enumerate(text.splitlines(), 1):
            if forbidden.search(line):
                fail(errors, "domain_purity", f"{p.relative_to(ROOT)}:{idx}: forbidden include '{line.strip()}'")


def check_abi_purity(errors: list[str]) -> None:
    abi_path = ROOT / "include" / "ShadowsInTheDarknessAPI.h"
    if not abi_path.exists():
        fail(errors, "abi_purity", "include/ShadowsInTheDarknessAPI.h is missing")
        return
    text = abi_path.read_text(encoding="utf-8")
    forbidden_tokens = [
        (r'#\s*include\s*[<"](?:RE/|SKSE/|REL/|domain/|engine/)', "forbidden internal/CommonLib include"),
        (r"\b(?:RE|SKSE|REL)::", "CommonLibSSE symbol leaked into public ABI"),
        (r"\bstd::(?:string|string_view|vector|optional|variant|function|shared_ptr|unique_ptr)\b", "non-ABI STL type"),
    ]
    for idx, line in enumerate(text.splitlines(), 1):
        stripped = line.split("//", 1)[0]
        for pattern, reason in forbidden_tokens:
            if re.search(pattern, stripped):
                fail(errors, "abi_purity", f"include/ShadowsInTheDarknessAPI.h:{idx}: {reason}: '{line.strip()}'")


def check_papyrus_sync(errors: list[str]) -> None:
    psc_path = ROOT / "scripts" / "Source" / "ShadowsInTheDarkness.psc"
    pex_path = ROOT / "scripts" / "ShadowsInTheDarkness.pex"
    plugin_path = ROOT / "src" / "Plugin.cpp"

    if not psc_path.exists():
        fail(errors, "papyrus_sync", "scripts/Source/ShadowsInTheDarkness.psc is missing")
        return

    psc_text = psc_path.read_text(encoding="utf-8")
    psc_funcs = set(
        re.findall(r"\bFunction\s+([A-Za-z_][A-Za-z0-9_]*)\s*\([^)]*\)\s+global\s+native\b", psc_text)
    )
    plugin_text = plugin_path.read_text(encoding="utf-8")
    cpp_funcs = set(
        re.findall(r'vm->RegisterFunction\(\s*"([A-Za-z_][A-Za-z0-9_]*)"\s*,\s*"ShadowsInTheDarkness"', plugin_text)
    )

    if psc_funcs != cpp_funcs:
        missing_in_cpp = sorted(psc_funcs - cpp_funcs)
        missing_in_psc = sorted(cpp_funcs - psc_funcs)
        if missing_in_cpp:
            fail(
                errors,
                "papyrus_sync",
                f"Declared in ShadowsInTheDarkness.psc but missing in Plugin.cpp: {missing_in_cpp}",
            )
        if missing_in_psc:
            fail(
                errors,
                "papyrus_sync",
                f"Bound in Plugin.cpp but missing in ShadowsInTheDarkness.psc: {missing_in_psc}",
            )

    if not pex_path.exists():
        fail(errors, "papyrus_sync", "scripts/ShadowsInTheDarkness.pex is missing (run .\\tools\\Dev.ps1 papyrus)")
    elif pex_path.stat().st_mtime + 1.0 < psc_path.stat().st_mtime:
        fail(
            errors,
            "papyrus_sync",
            "scripts/ShadowsInTheDarkness.pex is older than ShadowsInTheDarkness.psc (run .\\tools\\Dev.ps1 papyrus)",
        )


def check_ini_sync(errors: list[str]) -> None:
    ini_path = ROOT / "config" / "ShadowsInTheDarkness.ini"
    cfg_cpp_path = ROOT / "src" / "domain" / "OpenStealthConfig.cpp"

    cfg_text = cfg_cpp_path.read_text(encoding="utf-8").lower()
    ini_keys: set[str] = set()
    for idx, raw in enumerate(ini_path.read_text(encoding="utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith(";") or line.startswith("#") or line.startswith("["):
            continue
        if "=" not in line:
            continue
        key = line.split("=", 1)[0].strip().lower()
        ini_keys.add(key)
        if f'"{key}"' not in cfg_text:
            fail(
                errors,
                "ini_sync",
                f"config/ShadowsInTheDarkness.ini:{idx}: key '{key}' is not referenced in OpenStealthConfig.cpp",
            )

    cpp_keys = set(re.findall(r'key\s*==\s*"([a-z0-9_]+)"', cfg_text))
    for missing in sorted(cpp_keys - ini_keys):
        fail(
            errors,
            "ini_sync",
            f"src/domain/OpenStealthConfig.cpp: parsed key '{missing}' is missing from config/ShadowsInTheDarkness.ini",
        )


def check_encoding_hygiene(errors: list[str]) -> None:
    skip_dirs = {".git", ".xmake", "build", "dist", "__pycache__", ".vscode"}
    binary_exts = {".esp", ".esm", ".esl", ".pex", ".dll", ".pdb", ".lib", ".obj", ".zip", ".exe", ".wav", ".xwm", ".fuz", ".nif", ".dds", ".hkx", ".png"}

    for p in sorted(ROOT.rglob("*")):
        if not p.is_file():
            continue
        if any(part in skip_dirs for part in p.parts):
            continue
        if p.suffix.lower() in binary_exts:
            continue
        raw = p.read_bytes()
        rel = p.relative_to(ROOT)
        if raw.startswith(b"\xef\xbb\xbf"):
            fail(errors, "encoding_hygiene", f"{rel}: unexpected UTF-8 BOM")
        crlf = raw.count(b"\r\n")
        lf = raw.count(b"\n") - crlf
        if crlf > 0 and lf > 0:
            fail(errors, "encoding_hygiene", f"{rel}: mixed line endings ({crlf} CRLF, {lf} LF)")
        if p.suffix.lower() == ".ps1":
            try:
                raw.decode("ascii")
            except UnicodeDecodeError:
                fail(errors, "encoding_hygiene", f"{rel}: non-ASCII byte in .ps1 breaks Windows PowerShell 5.1 without BOM")


def main() -> int:
    errors: list[str] = []
    checks = [
        check_domain_purity,
        check_abi_purity,
        check_papyrus_sync,
        check_ini_sync,
        check_encoding_hygiene,
    ]
    for fn in checks:
        fn(errors)

    if errors:
        print(f"ShadowsInTheDarkness invariants FAILED ({len(errors)} issue(s)):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print(f"ShadowsInTheDarkness invariants OK ({len(checks)}/{len(checks)} checks passed)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
