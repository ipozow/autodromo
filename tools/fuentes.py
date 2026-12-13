#!/usr/bin/env python3
"""Create a deterministic source ZIP from the tracked working files."""
import argparse
from pathlib import Path
import stat
import subprocess
import zipfile


REQUIRED = {
    "CMakeLists.txt", "CMakePresets.json", "README.md", "CONTRIBUTING.md",
    "ROADMAP.md", "SECURITY.md", ".gitignore", ".gitattributes", "LICENSE", "NOTICE",
    "third_party/metal-cpp/LICENSE.txt", "assets/NOTICE.md", ".github/workflows/ci.yml",
}


def source_files(root):
    if (root / ".git").exists():
        index = subprocess.check_output(["git", "ls-files", "--cached", "-z"], cwd=root)
        paths = {Path(p.decode()) for p in index.split(b"\0") if p}
    else:
        # A release ZIP has no Git metadata. Allow repacking without network access.
        paths = {Path(name) for name in REQUIRED}
        allowed = {".cpp", ".mm", ".metal", ".h", ".hpp", ".py", ".sh", ".zsh", ".md", ".yml",
                   ".in", ".txt", ".supp", ".png", ".jpg", ".hdr", ".bht", ".cover", ".tif",
                   ".json", ".csv", ".gz"}
        for folder in (".github", "assets", "cmake", "docs", "shaders", "src", "tests", "third_party", "tools"):
            for item in (root / folder).rglob("*"):
                path = item.relative_to(root)
                if any(p.startswith(".") or p == "__pycache__" for p in path.parts[1:]):
                    continue
                if path.parts[:2] == ("docs", "mediciones") or not item.is_file():
                    continue
                if item.suffix in allowed or item.name in {"SHA256SUMS", "SENTINEL-SHA256SUMS"}:
                    paths.add(path)
    missing = REQUIRED - {p.as_posix() for p in paths}
    if missing:
        raise ValueError(f"Missing required source files {sorted(missing)}")
    for path in sorted(paths):
        item = root / path
        if not item.is_file() or item.resolve() != item or path.parts[0] in ("build", "out") or \
                path.parts[:2] == ("docs", "mediciones"):
            raise ValueError(f"Invalid source file {path}")
        yield item


def pack(output):
    root = Path(__file__).resolve().parents[1]
    files = list(source_files(root))
    if output.resolve() in files or output.is_symlink():
        raise ValueError("Output must be separate from the source files")
    with zipfile.ZipFile(output, "w") as archive:
        for item in sorted(files):
            entry = zipfile.ZipInfo("Autodromo/" + item.relative_to(root).as_posix(), (1980, 1, 1, 0, 0, 0))
            mode = 0o755 if item.stat().st_mode & stat.S_IXUSR else 0o644
            entry.create_system = 3
            entry.external_attr = (stat.S_IFREG | mode) << 16
            archive.writestr(entry, item.read_bytes(), compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(output) as archive:
        if len(archive.infolist()) != len(files) or archive.testzip() is not None:
            raise RuntimeError("Source ZIP failed verification")
    print(f"{output} · {len(files)} files")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    pack(parser.parse_args().output)
