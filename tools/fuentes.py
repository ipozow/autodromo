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
    "cmake/Engine.cmake", "cmake/iPhone.cmake", "cmake/iPhone.plist.in",
    "src/iphone/Main.mm", "src/iphone/Wheel.hpp", "docs/iphone.md", "tools/iphone.sh",
    "tests/phone_tests.cpp", "tests/phone_gpu_tests.cpp",
    "docs/garage.md", "docs/garage.png", "src/app/Garage.cpp", "src/app/Garage.hpp",
    "src/render/GarageHud.cpp", "src/render/GarageLayout.hpp", "src/render/GarageView.hpp",
    "src/render/Painter.hpp", "shaders/Studio.h", "src/sim/Cars.hpp", "src/sim/Records.cpp",
    "src/sim/Records.hpp", "src/sim/Conditions.hpp", "tools/Bodywork.cpp", "tools/Bodywork.hpp", "tests/fleet_tests.cpp",
    "src/sim/Career.hpp", "src/sim/RideSurface.hpp", "src/sim/RoadFilm.h", "src/sim/Spray.h",
    "src/sim/TrackLimits.hpp", "src/sim/Wipers.h",
    "src/render/Guidance.hpp", "src/render/Windscreen.hpp", "src/render/BladePath.h", "src/render/RearGlass.h", "src/render/WaterDrop.h", "src/render/TyreGround.hpp",
    "tools/Recovery.hpp", "tools/Cockpit.cpp", "tools/Cockpit.hpp", "shaders/Weather.h", "shaders/Damage.h", "shaders/Guidance.h",
    "shaders/Fracture.h", "shaders/Cabin.h", "shaders/Finishes.h", "shaders/Instruments.h", "shaders/Lamps.h",
    "tests/career_tests.cpp", "tests/conditions_tests.cpp", "tests/conditions_gpu_tests.cpp", "tests/RaceLine.hpp",
    "tests/TerrainChecks.hpp", "tests/terrain_tests.cpp", "src/render/Coverage.hpp",
    "tests/vehicle_features_tests.cpp", "tests/foliage_tests.cpp", "tests/guidance_tests.cpp",
    "docs/career.md", "docs/cockpit.md", "docs/dynamics.md", "docs/sound.md", "docs/vegetation.md",
    "docs/conditions.md", "docs/conditions.png", "docs/guide.png", "docs/inspection.png",
    "docs/awards.png", "docs/settings.png",
    "tests/garage_tests.cpp", "tests/garage_gpu_tests.cpp", "tests/records_tests.cpp",
    "src/sim/Racecraft.cpp", "src/sim/Racecraft.hpp", "src/sim/RacingLine.cpp", "src/sim/RacingLine.hpp",
    "src/sim/Race.cpp", "src/sim/Race.hpp", "src/render/RaceHud.cpp", "src/render/RaceHud.hpp",
    "src/world/RivalGeometry.cpp", "src/world/RivalGeometry.hpp", "src/world/Spa.cpp",
    "src/world/Crowd.cpp", "src/world/Crowd.hpp",
    "src/world/Course.cpp", "src/world/Course.hpp", "tests/race_gpu_tests.cpp",
    "tests/race_tests.cpp", "tests/competition_tests.cpp", "tests/spa_tests.cpp", "tests/rival_geometry_tests.cpp",
    "assets/Spa.bht", "tools/MakePreview.mm", "tools/spa.py", "tools/grid_benchmark.py", "tools/geo/spa/center.json", "tools/geo/spa/height.json",
    "tools/geo/spa/relief.gz", "tools/geo/spa/reduce.py", "tools/geo/spa/SHA256SUMS",
    "docs/spa.md", "docs/racing.md", "docs/spa.png", "docs/grid.png", "docs/circuits.png", "docs/race-menu.png",
    "third_party/metal-cpp/LICENSE.txt", "assets/NOTICE.md", ".github/workflows/ci.yml",
    "cmake/Metal.cmake", "docs/league.md", "docs/telemetry-reference.md", "tools/league_kit.py",
    "server/host.cpp", "server/autodromo.py", "server/engine.py", "server/duels.py",
    "server/standings.py", "server/Iniciar.command", "tests/league_tests.py",
    "tools/Telemetria.command", "tools/telemetria.py", "tools/telemetria.html.in", "tests/test_telemetria.py",
    "tools/Weekend.hpp", "tools/kit_telemetry.py", "tools/fps.py", "tools/Medir-FPS.command",
    "src/app/PitRadio.hpp", "src/world/Podium.cpp", "src/sim/WaterLine.hpp",
    "shaders/Cloudscape.h", "shaders/Grandstand.h", "shaders/Podium.h",
}


def source_files(root):
    if (root / ".git").exists():
        index = subprocess.check_output(["git", "ls-files", "--cached", "-z"], cwd=root)
        paths = {Path(p.decode()) for p in index.split(b"\0") if p}
    else:
        # A release ZIP has no Git metadata. Allow repacking without network access.
        paths = {Path(name) for name in REQUIRED}
        allowed = {".cpp", ".mm", ".metal", ".h", ".hpp", ".py", ".sh", ".zsh", ".md", ".yml",
                   ".in", ".cmake", ".txt", ".supp", ".png", ".jpg", ".hdr", ".bht", ".cover", ".tif",
                   ".json", ".csv", ".gz"}
        for folder in (".github", "assets", "cmake", "docs", "server", "shaders", "src", "tests", "third_party", "tools"):
            for item in (root / folder).rglob("*"):
                path = item.relative_to(root)
                if any(p.startswith(".") or p == "__pycache__" for p in path.parts[1:]):
                    continue
                if any(p.startswith("Vuelta-") for p in path.parts[1:]):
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
        if (path.name.endswith(".ghost") or ".sqlite3" in path.name or path.name in {"Telemetria.html", "vuelta.csv"}
                or any(p.startswith("Vuelta-") for p in path.parts)):
            raise ValueError("Local driver records cannot be distributed")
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
