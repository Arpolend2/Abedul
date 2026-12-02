"""Integration tests using an unmodified official Linux musl Typst binary."""
import os
import configparser
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

LAUNCHER = Path(sys.argv[1]).resolve()
ENGINE = Path(sys.argv[2]).resolve()
PROBE = LAUNCHER.with_name("sandbox-probe")
sys.argv[1:] = []


class DesktopConfigTests(unittest.TestCase):
    def test_gui_exec_is_not_coalesced_with_headless_service(self):
        desktop = configparser.ConfigParser(interpolation=None)
        desktop.optionxform = str
        desktop.read(Path(__file__).resolve().parents[1] / "ru.abedul.typst.desktop")
        self.assertEqual(desktop["Desktop Entry"].get("X-Nemo-Single-Instance"), "no")
        self.assertEqual(desktop["Desktop Entry"].get("X-Aurora-Single-Cover"), "yes")
        self.assertNotIn("Intents", desktop["Desktop Entry"])
        for key in ("Permissions", "OrganizationName", "ApplicationName",
                    "ExecDBus", "ExportDBusInterfaces"):
            self.assertIn(key, desktop["X-Application"])
            self.assertNotIn(key, desktop["Desktop Entry"])
        self.assertNotIn("Intents", desktop["X-Application"])


class RuntimeTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="abedul-typst-test-")
        self.base = Path(self.temp.name)
        self.runtime = self.base / "runtime"
        self.runtime.mkdir()
        shutil.copy2(ENGINE, self.runtime / "typst")
        self.work = self.base / "job"
        self.source = self.work / "source"
        self.source.mkdir(parents=True)
        (self.work / "output").mkdir()

    def tearDown(self):
        self.temp.cleanup()

    def compile(self, text, root="main.typ", expected=0):
        main = self.source / root
        main.parent.mkdir(parents=True, exist_ok=True)
        main.write_text(text, encoding="utf-8")
        process = subprocess.run(
            [str(LAUNCHER), str(self.runtime), str(self.work), root],
            env={"ABEDUL_TYPST_PARENT_PID": str(os.getpid())},
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            timeout=15,
        )
        if expected == 0:
            self.assertEqual(process.returncode, 0, process.stderr.decode(errors="replace"))
            self.assertTrue((self.work / "output" / "abedul.pdf").read_bytes().startswith(b"%PDF-"))
        else:
            self.assertEqual(process.returncode, expected, process.stderr.decode(errors="replace"))
            self.assertFalse((self.work / "output" / "abedul.pdf").exists())
        return process

    def test_embedded_fonts_math_and_cyrillic(self):
        self.compile("= Hello Typst\nПривет, Аврора!\n$ sum_(i=1)^n i = (n (n+1))/2 $\n")

    def test_nested_local_import_and_image(self):
        (self.source / "shared.typ").write_text('#let title = "Nested offline project"')
        (self.source / "image.svg").write_text(
            '<svg xmlns="http://www.w3.org/2000/svg" width="20" height="20">'
            '<rect width="20" height="20" fill="red"/></svg>'
        )
        self.compile('#import "../shared.typ": title\n= #title\n#image("../image.svg")', "chapter/main.typ")

    def test_preview_package_is_not_downloaded(self):
        result = self.compile('#import "@preview/definitely-not-installed:0.1.0": *', expected=1)
        self.assertIn(b"package", result.stderr.lower())
        self.assertFalse(any((self.work / "package-cache").rglob("*.typ")))

    def test_prepopulated_package_path_rejects_files_and_symlinks(self):
        packages = self.work / "packages"
        packages.write_text("not a package directory")
        self.compile("= Test", expected=125)
        packages.unlink()
        packages.symlink_to(self.source, target_is_directory=True)
        self.compile("= Test", expected=125)

    def test_root_escape_is_rejected(self):
        (self.work / "secret.txt").write_text("outside-project-secret")
        result = self.compile('#read("../secret.txt")', expected=1)
        self.assertNotIn(b"outside-project-secret", result.stdout + result.stderr)

    def test_symlink_escape_is_rejected(self):
        (self.work / "secret.txt").write_text("outside-project-secret")
        (self.source / "secret.txt").symlink_to(self.work / "secret.txt")
        result = self.compile('#read("secret.txt")', expected=125)
        self.assertNotIn(b"outside-project-secret", result.stdout + result.stderr)

    def test_syntax_diagnostic_has_location(self):
        result = self.compile("#let broken = (", expected=1)
        self.assertIn(b"main.typ:", result.stderr)

    def test_launcher_rejects_invalid_root(self):
        result = subprocess.run(
            [str(LAUNCHER), str(self.runtime), str(self.work), "../main.typ"],
            env={"ABEDUL_TYPST_PARENT_PID": str(os.getpid())},
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=3,
        )
        self.assertEqual(result.returncode, 125)

    def test_syscalls_environment_descriptors_and_limits(self):
        self.assertTrue(PROBE.is_file(), "Build the host sandbox-probe target first")
        shutil.copy2(PROBE, self.runtime / "typst")
        (self.source / "main.typ").write_text("= Probe")
        with (self.base / "inherited-secret").open("w") as inherited:
            result = subprocess.run(
                [str(LAUNCHER), str(self.runtime), str(self.work), "main.typ"],
                env={"ABEDUL_TYPST_PARENT_PID": str(os.getpid()), "ABEDUL_PRIVATE_TEST": "secret"},
                pass_fds=(inherited.fileno(),), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                timeout=3,
            )
        self.assertEqual(result.returncode, 0, result.stderr.decode(errors="replace"))
        self.assertEqual(result.stdout.strip(), b"isolation-ok")


if __name__ == "__main__":
    unittest.main()
