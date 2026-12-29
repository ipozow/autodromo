#!/usr/bin/env python3
"""Bundle the optional Apple silicon competition host from a local build."""
import argparse
import os
from pathlib import Path
import stat
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
BUNDLE = "Autodromo-Liga"
SOURCES = (
    "server/autodromo.py", "server/duels.py", "server/standings.py", "server/engine.py",
    "assets/MountPanorama.bht", "assets/Spa.bht", "assets/NOTICE.md", "LICENSE", "NOTICE",
)


def kit(build, output):
    library = build.resolve() / "librace_host.dylib"
    if not library.is_file() or library.is_symlink():
        raise ValueError(f"Build race_host first in {build}")
    arch = subprocess.check_output(["/usr/bin/lipo", "-archs", library], text=True).strip()
    if arch != "arm64":
        raise ValueError(f"Expected an arm64 host, got {arch}")
    subprocess.run(["/usr/bin/codesign", "--verify", "--strict", library], check=True)
    # An explicit allowlist keeps the league database, cached Python files
    # and driver credentials out even when repacking a used installation.
    files = {name: ROOT / name for name in SOURCES}
    files["Iniciar.command"] = ROOT / "server/Iniciar.command"
    files["League.md"] = ROOT / "docs/league.md"
    files["lib/librace_host.dylib"] = library
    if output.suffix != ".zip" or output.is_symlink():
        raise ValueError("Use a dedicated ZIP path")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        packed = Path(temp) / "kit.zip"
        with ZipFile(packed, "w") as archive:
            for name, path in sorted(files.items()):
                if not path.is_file() or path.is_symlink() or not path.stat().st_size:
                    raise ValueError(f"Missing kit input {name}")
                mode = 0o755 if name.endswith((".command", ".dylib")) else 0o644
                entry = ZipInfo(f"{BUNDLE}/{name}")
                entry.create_system = 3
                entry.external_attr = (stat.S_IFREG | mode) << 16
                archive.writestr(entry, path.read_bytes(), compress_type=ZIP_DEFLATED, compresslevel=9)
        with ZipFile(packed) as archive:
            if archive.testzip() is not None or len(archive.namelist()) != len(files):
                raise RuntimeError("League package failed verification")
        os.replace(packed, output)
    print(f"{output} · {len(files)} files")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build/compat")
    parser.add_argument("--output", type=Path, default=ROOT / "out/Autodromo-Liga.zip")
    options = parser.parse_args()
    kit(options.build, options.output)
