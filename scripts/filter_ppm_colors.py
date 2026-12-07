"""Filter a .ppm image using the real C++ color-detection logic in DetectionCommon.h.

Compiles scripts/color_filter_cpp.cpp (which directly #includes DetectionCommon.h)
into a native DLL when missing or stale, then runs each detection logic on the .ppm
buffer and writes a filtered P6 .ppm output per logic.
"""

from __future__ import annotations

import argparse
import ctypes
import os
import shutil
import subprocess
from pathlib import Path

import numpy as np


REPO_ROOT = Path(__file__).resolve().parent.parent
INCLUDE_DIR = REPO_ROOT / "BlueFireColorbot"
DETECTION_HEADER = INCLUDE_DIR / "DetectionCommon.h"
CPP_SOURCE = Path(__file__).resolve().parent / "color_filter_cpp.cpp"
BUILD_DIR = Path(__file__).resolve().parent / ".build"
DLL_PATH = BUILD_DIR / "color_filter_cpp.dll"

# (description, color_mode matching colourbot::TargetColor, clustered flag)
DETECTION_LOGICS: dict[str, tuple[str, int, int]] = {
    "purple": (
        "C++ colourbot::IsTargetColor(..., TargetColor::Purple)",
        0,
        0,
    ),
    "purple_clustered": (
        "C++ TargetColor::Purple + 8-neighbor cluster filter",
        0,
        1,
    ),
    "dark_red": (
        "C++ colourbot::IsTargetColor(..., TargetColor::DarkRed)",
        1,
        0,
    ),
    "dark_red_clustered": (
        "C++ TargetColor::DarkRed + 8-neighbor cluster filter",
        1,
        1,
    ),
}


def find_vcvars64() -> Path | None:
    """Locate vcvars64.bat via vswhere.exe if available."""
    pf86 = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
    vswhere = Path(pf86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if not vswhere.is_file():
        return None

    proc = subprocess.run(
        [
            str(vswhere),
            "-latest",
            "-products",
            "*",
            "-requires",
            "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
            "-property",
            "installationPath",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    install_dir = proc.stdout.strip().splitlines()[0] if proc.stdout.strip() else ""
    if not install_dir:
        return None

    vcvars = Path(install_dir) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
    return vcvars if vcvars.is_file() else None


def ensure_cpp_dll(force_rebuild: bool = False) -> ctypes.CDLL:
    """Build color_filter_cpp.dll if missing or older than C++ sources, then load it."""
    needs_build = force_rebuild or not DLL_PATH.is_file()
    if not needs_build:
        dll_mtime = DLL_PATH.stat().st_mtime
        src_mtime = max(DETECTION_HEADER.stat().st_mtime, CPP_SOURCE.stat().st_mtime)
        needs_build = src_mtime > dll_mtime

    if needs_build:
        BUILD_DIR.mkdir(parents=True, exist_ok=True)
        obj_path = BUILD_DIR / "color_filter_cpp.obj"
        implib_path = BUILD_DIR / "color_filter_cpp.lib"

        cl_cmd = (
            f'cl /nologo /O2 /EHsc /std:c++17 /LD '
            f'/I "{INCLUDE_DIR}" '
            f'/Fo"{obj_path}" '
            f'/Fe"{DLL_PATH}" '
            f'"{CPP_SOURCE}" '
            f'/link /IMPLIB:"{implib_path}" /OUT:"{DLL_PATH}"'
        )

        vcvars = find_vcvars64()
        if vcvars is not None:
            full_cmd = f'call "{vcvars}" >nul && {cl_cmd}'
        elif shutil.which("cl"):
            full_cmd = cl_cmd
        else:
            raise RuntimeError(
                "Could not locate MSVC compiler (cl.exe / vcvars64.bat) to compile DetectionCommon.h."
            )

        print(f"Building C++ detector DLL from {DETECTION_HEADER.name}...")
        proc = subprocess.run(full_cmd, shell=True, capture_output=True, text=True)
        if proc.returncode != 0:
            raise RuntimeError(
                f"C++ compilation failed (exit {proc.returncode}):\n{proc.stdout}\n{proc.stderr}"
            )

    lib = ctypes.CDLL(str(DLL_PATH))
    lib.FilterRgbBuffer.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.POINTER(ctypes.c_uint64),
    ]
    lib.FilterRgbBuffer.restype = ctypes.c_int
    return lib


def read_ppm(path: Path) -> tuple[int, int, np.ndarray]:
    """Read a binary (P6) or ASCII (P3) PPM file into an (H, W, 3) uint8 array."""
    raw = path.read_bytes()
    n = len(raw)
    idx = 0

    def next_token() -> bytes:
        nonlocal idx
        while idx < n:
            b = raw[idx]
            if b in (9, 10, 13, 32):
                idx += 1
            elif b == 35:
                nl = raw.find(b"\n", idx)
                idx = n if nl == -1 else nl + 1
            else:
                break
        start = idx
        while idx < n and raw[idx] not in (9, 10, 13, 32, 35):
            idx += 1
        return raw[start:idx]

    magic = next_token()
    if magic not in (b"P6", b"P3"):
        raise ValueError(f"Unsupported PPM format {magic!r} in {path}; expected P6 or P3.")

    width = int(next_token())
    height = int(next_token())
    maxval = int(next_token())
    if width <= 0 or height <= 0 or maxval <= 0 or maxval > 255:
        raise ValueError(f"Invalid PPM header ({width}x{height}, maxval={maxval}) in {path}.")

    if magic == b"P6":
        if idx >= n or raw[idx] not in (9, 10, 13, 32):
            raise ValueError(f"Malformed P6 header terminator in {path}.")
        idx += 1
        expected = width * height * 3
        payload = raw[idx : idx + expected]
        if len(payload) < expected:
            raise ValueError(
                f"Truncated P6 pixel data in {path}: expected {expected} bytes, got {len(payload)}."
            )
        img = np.frombuffer(payload, dtype=np.uint8).reshape((height, width, 3)).copy()
    else:
        values = [int(next_token()) for _ in range(width * height * 3)]
        img = np.array(values, dtype=np.uint8).reshape((height, width, 3))

    if maxval != 255:
        img = np.rint(img.astype(np.float32) * (255.0 / maxval)).astype(np.uint8)

    return width, height, np.ascontiguousarray(img, dtype=np.uint8)


def write_ppm(path: Path, img: np.ndarray) -> None:
    """Write an (H, W, 3) uint8 RGB array as a binary P6 PPM file."""
    height, width, channels = img.shape
    if channels != 3:
        raise ValueError(f"Expected 3-channel RGB image, got shape {img.shape}.")
    header = f"P6\n{width} {height}\n255\n".encode("ascii")
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb") as f:
        f.write(header)
        f.write(np.ascontiguousarray(img, dtype=np.uint8).tobytes())


def process_ppm(
    lib: ctypes.CDLL,
    input_path: Path,
    out_dir: Path,
    logics: list[str],
    out_ext: str,
) -> list[Path]:
    """Run compiled C++ detection logics on input_path and write filtered PPMs."""
    width, height, img = read_ppm(input_path)
    total_pixels = width * height
    written: list[Path] = []
    suffix = out_ext if out_ext.startswith(".") else f".{out_ext}"

    in_ptr = img.ctypes.data_as(ctypes.POINTER(ctypes.c_uint8))
    filtered = np.empty_like(img)
    out_ptr = filtered.ctypes.data_as(ctypes.POINTER(ctypes.c_uint8))
    matched_c = ctypes.c_uint64(0)

    print(f"Input: {input_path} ({width}x{height}, {total_pixels:,} pixels)")
    for name in logics:
        desc, color_mode, clustered = DETECTION_LOGICS[name]
        rc = lib.FilterRgbBuffer(
            in_ptr,
            out_ptr,
            width,
            height,
            color_mode,
            clustered,
            ctypes.byref(matched_c),
        )
        if rc != 0:
            raise RuntimeError(f"C++ FilterRgbBuffer failed with code {rc} for logic '{name}'.")

        matched = int(matched_c.value)
        pct = (matched / total_pixels) * 100.0 if total_pixels else 0.0

        out_path = out_dir / f"{input_path.stem}_{name}{suffix}"
        write_ppm(out_path, filtered)
        written.append(out_path)
        print(f"  [{name}] {matched:,} matched ({pct:.4f}%) -> {out_path} ({desc})")

    return written


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Filter a .ppm screenshot using the compiled C++ DetectionCommon.h logics."
    )
    parser.add_argument("input_ppm", type=Path, help="Path to input .ppm file.")
    parser.add_argument(
        "-o",
        "--out-dir",
        type=Path,
        default=None,
        help="Output directory (defaults to input file's directory).",
    )
    parser.add_argument(
        "-l",
        "--logic",
        nargs="+",
        choices=["all", *DETECTION_LOGICS.keys()],
        default=["all"],
        help="Which detection logics to run (default: all).",
    )
    parser.add_argument(
        "--ext",
        default=".ppm",
        help="Output file extension (default: .ppm).",
    )
    parser.add_argument(
        "--rebuild",
        action="store_true",
        help="Force recompilation of the C++ detector DLL.",
    )
    args = parser.parse_args()

    if not args.input_ppm.is_file():
        raise FileNotFoundError(f"Input file not found: {args.input_ppm}")

    lib = ensure_cpp_dll(force_rebuild=args.rebuild)
    out_dir = args.out_dir if args.out_dir is not None else args.input_ppm.parent
    selected = list(DETECTION_LOGICS.keys()) if "all" in args.logic else list(dict.fromkeys(args.logic))

    process_ppm(lib, args.input_ppm, out_dir, selected, args.ext)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
