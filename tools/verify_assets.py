#!/usr/bin/env python3
"""Validate a Westward IV: All Aboard! retail install against the build this port targets.

Fails closed. A different release has different code addresses, so a lift from
the wrong binary produces plausible-looking C that is actually broken.

Usage:
    python3 tools/verify_assets.py --dir "/path/to/Westward IV - All Aboard"
    python3 tools/verify_assets.py --dir ... --json work/assets_manifest.json --dump-imports work
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

REQUIRED = {
    "Westward_IV.exe": (
        5_449_040,
        "1173d320bbd8f675296e4de6001d0ada8d53ba1e9f4cd50ff32223733ea72d60",
    ),
    "game.ww4": (
        75_782_124,
        "cff3fadf9ad89c6aab5109096794a3813eb0a0f840feb74494bafa6f132b33a0",
    ),
    "common.ww4": (
        404_846,
        "4aa230daf78e65d6e68421e685ef73d94571ad03bcd74a3b718c7a3c6dd95ef6",
    ),
    "WestwardIV_00.data": (
        179_105,
        "dcc17de209adaa8e9b80693b606ded6a2be24a13a315712886b03bd8f42c4e03",
    ),
    "WestwardIV_01.data": (
        717_812,
        "5e032edbbf60a65d4ab0ded8f237a800f9d9b9f13fa08ac294c939b96e0634d5",
    ),
    "main.cs": (
        9_892,
        "80af937fecd72661f636c694db219c2b63d2f06fd60eafd63c6a16118596bcc4",
    ),
}

OPTIONAL = {
    "opengl2d3d.dll": (
        274_432,
        "bd5e03afe73ff7aa1539bee4998b56b0d4add9372ed9f415d8930604f999aef9",
    ),
    "glu2d3d.dll": (
        90_112,
        "f0402e5e724420a5742fbb4db573903f6dbe5c209b8d7f4c0ce8e8e01ffb17fe",
    ),
    "OpenAL32.dll": (
        86_016,
        "4169b590f32685922aa1d07638e784e2b51ea3cc7858dcc18ff2bbb75c1f54e9",
    ),
    "wrap_oal.dll": (
        262_144,
        "15641a864af550d90f8aed66dc1382c00891fd20af5dc4d07d2509a3495a83c3",
    ),
    "slgwcsvs.dll": (
        872_448,
        "9af1a464090b62789960d65542b3217e22559b59f80b82e7909ce7dd89acc548",
    ),
    "unicows.dll": (
        258_352,
        "f06f36fa03a5db4980c9d1120ada1d9e558515be73eff5b7cd34c48c0d9afd35",
    ),
}

API_NAME_RE = re.compile(r"^(?:gl|wgl|glu|al|alc|alut)[A-Z][A-Za-z0-9_]{2,}$")


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def dump_imports(retail_dir: Path, out_dir: Path) -> None:
    import pefile

    exe_path = retail_dir / "Westward_IV.exe"
    pe = pefile.PE(str(exe_path))
    static: dict[str, list[str]] = {}
    total = 0
    for entry in pe.DIRECTORY_ENTRY_IMPORT:
        dll = entry.dll.decode("latin1")
        syms = []
        for imp in entry.imports:
            if imp.name:
                syms.append(imp.name.decode("latin1"))
            else:
                syms.append(f"ord_{imp.ordinal}")
            total += 1
        static[dll] = sorted(syms)

    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "static_imports.json").write_text(
        json.dumps({"total": total, "dlls": static}, indent=2) + "\n"
    )

    raw_exe = exe_path.read_bytes()
    gl_al_strings = sorted({
        m.group(0).decode("latin1")
        for m in re.finditer(rb"[\x20-\x7e]{4,}", raw_exe)
        if API_NAME_RE.match(m.group(0).decode("latin1"))
    })
    gl_exports: list[str] = []
    gl_dll = retail_dir / "opengl2d3d.dll"
    if gl_dll.is_file():
        gpe = pefile.PE(str(gl_dll))
        for e in gpe.DIRECTORY_ENTRY_EXPORT.symbols:
            if e.name:
                gl_exports.append(e.name.decode("latin1"))

    (out_dir / "dynamic_imports.json").write_text(
        json.dumps(
            {
                "exe_gl_al_strings": gl_al_strings,
                "opengl2d3d_exports": sorted(gl_exports),
            },
            indent=2,
        )
        + "\n"
    )
    print(
        f"dumped {total} static imports across {len(static)} DLLs and "
        f"{len(gl_al_strings)} dynamic GL/AL probes to {out_dir}"
    )


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--dir", required=True, type=Path, help="retail install directory")
    ap.add_argument("--json", type=Path, help="write a manifest here")
    ap.add_argument("--dump-imports", type=Path, help="write static_imports.json & dynamic_imports.json here")
    args = ap.parse_args()

    if not args.dir.is_dir():
        print(f"not a directory: {args.dir}", file=sys.stderr)
        return 1

    manifest: dict = {"dir": str(args.dir.resolve()), "files": {}, "ok": True}
    print(f"{'file':24s} {'size':>11s}  status")
    print("-" * 54)

    for name, (size, digest) in REQUIRED.items():
        path = args.dir / name
        entry = {"expected_size": size, "expected_sha256": digest}
        if not path.is_file():
            print(f"{name:24s} {'-':>11s}  MISSING")
            entry["status"] = "missing"
            manifest["ok"] = False
        else:
            got_size = path.stat().st_size
            got_hash = sha256(path)
            entry.update(actual_size=got_size, actual_sha256=got_hash)
            if got_size != size or got_hash != digest:
                print(f"{name:24s} {got_size:>11,}  MISMATCH (not the supported build)")
                entry["status"] = "mismatch"
                manifest["ok"] = False
            else:
                print(f"{name:24s} {got_size:>11,}  ok")
                entry["status"] = "ok"
        manifest["files"][name] = entry

    for name, (size, digest) in OPTIONAL.items():
        path = args.dir / name
        if path.is_file():
            got = path.stat().st_size
            got_hash = sha256(path)
            ok_opt = (got == size and got_hash == digest)
            print(f"{name:24s} {got:>11,}  {'ok' if ok_opt else 'differs (optional)'}")
            manifest["files"][name] = {
                "actual_size": got,
                "expected_size": size,
                "actual_sha256": got_hash,
                "expected_sha256": digest,
                "status": "ok" if ok_opt else "differs",
            }
        else:
            print(f"{name:24s} {'-':>11s}  missing (optional)")

    print("-" * 54)
    print("SUPPORTED BUILD" if manifest["ok"] else "NOT THE SUPPORTED BUILD")
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(manifest, indent=2) + "\n")
        print(f"manifest written to {args.json}")
    if manifest["ok"] and args.dump_imports:
        dump_imports(args.dir, args.dump_imports)
    return 0 if manifest["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
