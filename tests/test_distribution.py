"""Check Git, offline repackaging and the public documentation together."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]


class Distribution(unittest.TestCase):
    def test_source_archive(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            archive = base / "source.zip"
            subprocess.run([sys.executable, ROOT / "tools/fuentes.py", archive], check=True, cwd=ROOT)
            with zipfile.ZipFile(archive) as package:
                names = {name.removeprefix("Autodromo/") for name in package.namelist()}
                self.assertEqual(len(names), len(package.infolist()))
                self.assertIn("NOTICE", names)
                self.assertIn("tools/Medir-FPS.command", names)
                self.assertTrue(package.getinfo("Autodromo/tools/Medir-FPS.command").external_attr >> 16 & 0o100)
                self.assertTrue(package.getinfo("Autodromo/tools/Telemetria.command").external_attr >> 16 & 0o100)
                for file in ("tools/telemetria.py", "tools/telemetria.html.in", "tests/test_telemetria.py"):
                    self.assertIn(file, names)
                self.assertIn("shaders/Studio.h", names)
                self.assertIn("src/sim/Records.cpp", names)
                for unit in ("Race", "RacingLine", "Racecraft"):
                    self.assertIn(f"src/sim/{unit}.cpp", names)
                    self.assertIn(f"src/sim/{unit}.hpp", names)
                self.assertIn("tests/competition_tests.cpp", names)
                for unit in ("Career.hpp", "Conditions.hpp", "TrackLimits.hpp", "RoadFilm.h",
                             "RideSurface.hpp", "Spray.h", "Wipers.h"):
                    self.assertIn(f"src/sim/{unit}", names)
                for unit in ("Cabin", "Damage", "Finishes", "Fracture", "Guidance", "Instruments", "Lamps", "Weather"):
                    self.assertIn(f"shaders/{unit}.h", names)
                for doc in ("career", "cockpit", "conditions", "dynamics", "sound", "vegetation"):
                    self.assertIn(f"docs/{doc}.md", names)
                for image in ("conditions", "guide", "inspection", "awards", "settings"):
                    self.assertIn(f"docs/{image}.png", names)
                for file in ("server/host.cpp", "server/Iniciar.command", "server/standings.py",
                             "src/app/PitRadio.hpp", "tools/kit_telemetry.py", "tools/Weekend.hpp",
                             "tools/league_kit.py", "tools/fps.py", "cmake/Metal.cmake"):
                    self.assertIn(file, names)
                command = package.getinfo("Autodromo/server/Iniciar.command")
                self.assertTrue(command.external_attr >> 16 & 0o100)
                self.assertIn("tools/Cockpit.cpp", names)
                self.assertIn("src/render/BladePath.h", names)
                self.assertIn("assets/Spa.bht", names)
                self.assertIn("tools/geo/spa/relief.gz", names)
                self.assertIn("docs/spa.md", names)
                self.assertFalse(any(".sqlite3" in name for name in names))
                self.assertIn("LICENSE", names)
                self.assertIn("tools/spot/README.md", names)
                self.assertIn("tests/fixtures/panorama/escalas.csv.gz", names)
                self.assertTrue(all(not s.startswith(("docs/mediciones/", ".git/", "build/", "out/"))
                                    and not s.endswith((".ghost", ".pyc", ".key", ".p12", ".env"))
                                    for s in names))
                if (ROOT / ".git").exists():
                    tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT)
                    self.assertEqual(names, set(os.fsdecode(tracked).split("\0")) - {""})
            subprocess.run(["/usr/bin/unzip", "-q", archive, "-d", base], check=True)
            copied = base / "Autodromo"
            second = base / "repacked.zip"
            subprocess.run([sys.executable, "tools/fuentes.py", second], cwd=copied, check=True)
            self.assertTrue(archive.read_bytes() == second.read_bytes(), "Offline source ZIP differs")
            for name in sorted(names):
                if name.endswith(".md") and not name.startswith("third_party/"):
                    self.check_links(copied / name, copied)

    def check_links(self, document, root):
        for link in re.findall(r"\]\(([^)\s]+)\)", document.read_text(encoding="utf-8")):
            path = link.split("#", 1)[0]
            if not path or path.startswith("https://"):
                continue
            target = (document.parent / path).resolve()
            self.assertTrue(target.is_relative_to(root.resolve()) and target.exists(),
                            f"Broken link in {document.name}: {link}")


if __name__ == "__main__":
    unittest.main()
