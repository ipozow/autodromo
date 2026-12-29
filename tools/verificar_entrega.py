#!/usr/bin/env python3
"""Verify local Autódromo packages and rebuild from the source archive."""
import argparse
from filecmp import cmp
from pathlib import Path
import plistlib
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory


def run(*args, cwd):
    subprocess.run(args, cwd=cwd, check=True)


def identical(a, b):
    if not cmp(a, b, shallow=False):
        raise RuntimeError(f"Files differ between {a} and {b}")
    print(f"Matched {a.name}", flush=True)


def verify_app(bundle):
    contents = bundle / "Contents"
    run("/usr/bin/codesign", "--verify", "--deep", "--strict", bundle, cwd=bundle.parent)
    run("/usr/bin/plutil", "-lint", contents / "Info.plist", cwd=bundle.parent)
    exe = contents / "MacOS" / "Autodromo"
    if subprocess.check_output(["/usr/bin/lipo", "-archs", exe], text=True).strip() != "arm64":
        raise RuntimeError(f"Unexpected architecture in {exe}")
    return exe


def examples():
    """Deterministic in-engine shots for release comparisons."""
    trial = ["--lap", "2", "--follow"]
    race = ["--track", "spa", "--race", "--car", "filo", "--light", "afternoon", "--no-hints"]
    return [
        ("spa", (1600, 900), race + ["--at", "28.5"]),
        ("grid", (1600, 900), race + ["--at", "8.8", "--mixed-grid", "--camera", "front"]),
        ("conditions", (1600, 900), ["--track", "spa", "--weather", "storm", "--race", "--mixed-grid",
                                     "--car", "arco", "--at", "13", "--camera", "cabin", "--no-hud"]),
        ("guide", (1600, 900), ["--track", "spa", "--car", "filo", "--light", "afternoon", "--guide",
                                "--no-hud", "--at", "116.3"]),
        ("mount-panorama", (1280, 800), trial + ["--at", "108.57"]),
        ("cabina-contrarreloj", (1280, 800), trial + ["--at", "108.57", "--camera", "cabin"]),
        ("tiempos-sector", (1200, 750), trial + ["--at", "199.7", "--completed", "--times"]),
        ("analisis-dipper", (1200, 750),
         trial + ["--at", "199.7", "--completed", "--review", "14", "--cursor", "4.8", "--telemetry"]),
    ]


def capture(executable, target, size, flags):
    run(executable, "--size", f"{size[0]}x{size[1]}", *flags, "--capture", target, cwd=target.parent)
    with target.open("rb") as f:
        header = f.read(24)
    if header[:8] != b"\x89PNG\r\n\x1a\n" or struct.unpack(">II", header[16:24]) != size:
        raise RuntimeError(f"Invalid capture in {target}")


def compare_session_views(project, work, resources, preset):
    """Exercise garage and crash views using generated profiles and shipped assets."""
    fixtures = {
        "garage_gpu_tests": {
            "garage-filo": "garage", "mac-circuits": "circuits",
            "mac-race-setup": "race-menu", "mac-settings": "settings",
            "mac-awards": "awards",
        },
        "conditions_gpu_tests": {"impact-report": "inspection"},
    }
    for executable, images in fixtures.items():
        with TemporaryDirectory(dir=work) as directory:
            target = Path(directory)
            run(project / "build" / preset / executable, resources, target, cwd=work)
            for result, reference in images.items():
                identical(target / f"{result}.png", project / "docs" / f"{reference}.png")


def verify(directory, work, exact):
    run("/usr/bin/shasum", "-a", "256", "-c", "SHA256SUMS", cwd=directory)
    run("/usr/bin/ditto", "-x", "-k", directory / "Autodromo-arm64.zip", work, cwd=directory)
    sources = directory / "Autodromo-fuentes.zip"
    run("/usr/bin/unzip", "-q", sources, "-d", work, cwd=directory)
    project = work / "Autodromo"
    installed = work / "Autodromo.app"
    shipped = verify_app(installed)
    identical(shipped, verify_app(directory / "Autodromo.app"))
    run("/usr/bin/shasum", "-a", "256", "-c", project / "assets" / "SHA256SUMS",
        cwd=installed / "Contents" / "Resources")

    run(sys.executable, "tools/spa.py", "tools/geo/spa", work / "Spa.bht", cwd=project)
    identical(work / "Spa.bht", project / "assets" / "Spa.bht")
    info = plistlib.loads((installed / "Contents" / "Info.plist").read_bytes())
    minimum = int(info["LSMinimumSystemVersion"].split(".")[0])
    preset = "compat" if minimum < 26 else "release"
    print(f"Rebuilding {info['CFBundleShortVersionString']} using {preset}", flush=True)
    run("cmake", "--preset", preset, cwd=project)
    run("cmake", "--build", "--preset", preset, cwd=project)
    run("cmake", "--build", "--preset", preset, "--target", "make_preview", "make_trailer", cwd=project)
    run("ctest", "--preset", preset, "--output-on-failure", cwd=project)
    run(sys.executable, "tests/test_mediciones.py", "-v", cwd=project)
    rebuilt = project / "build" / preset / "Autodromo.app"
    built = verify_app(rebuilt)
    run("/usr/bin/unzip", "-q", directory / "Autodromo-Liga.zip", "-d", work, cwd=directory)
    host = work / "Autodromo-Liga"
    library = host / "lib" / "librace_host.dylib"
    run("/usr/bin/codesign", "--verify", "--strict", library, cwd=host)
    for name in ("autodromo.py", "engine.py", "duels.py", "standings.py"):
        identical(host / "server" / name, project / "server" / name)
    identical(host / "Iniciar.command", project / "server" / "Iniciar.command")
    run(sys.executable, "tests/league_tests.py", library, rebuilt.parent / "exchange_tests",
        "--client", rebuilt.parent / "network_tests", cwd=project)
    # The audio pass samples the full edit and verifies the corner timings
    # printed in the overlays, without encoding or saving a video.
    subprocess.run([rebuilt.parent / "make_trailer", rebuilt / "Contents" / "Resources", "audio"],
                   cwd=work, stdout=subprocess.DEVNULL, check=True)

    for image, size, flags in examples():
        for label, executable in [("paquete", shipped), ("fuentes", built)]:
            target = work / f"{label}-{image}.png"
            capture(executable, target, size, flags)
            if exact:
                identical(target, project / "docs" / f"{image}.png")
    if exact:
        compare_session_views(project, work, installed / "Contents" / "Resources", preset)
        for name in ("LICENSE", "NOTICE", "NOTICE.md", "LICENSE.txt", "Cala.admesh", "Bruma.admesh", "Filo.admesh", "Arco.admesh", "Race.metallib", "Autodromo.icns", "Bathurst.ambient", "Spa.ambient", "Bahia.ambient", "Spa.bht"):
            relative = Path("Contents", "Resources", name)
            identical(installed / relative, rebuilt / relative)
        run(sys.executable, "tools/fuentes.py", work / sources.name, cwd=project)
        identical(sources, work / sources.name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", nargs="?", type=Path, default=Path("out"))
    parser.add_argument("--exact", action="store_true",
                        help="Require identical captures, resources and source ZIP on the same machine.")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1] / "build"
    root.mkdir(exist_ok=True)
    # A separate workspace also verifies quoting of paths with spaces.
    with TemporaryDirectory(dir=root, prefix="Verificación ") as temp:
        verify(args.directory.resolve(), Path(temp), args.exact)
    print("Packages, resources and tests verified.")
