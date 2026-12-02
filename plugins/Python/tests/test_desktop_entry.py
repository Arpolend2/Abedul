import configparser
import unittest
from pathlib import Path


DESKTOP_FILE = Path(__file__).resolve().parents[1] / "ru.abedul.python.desktop"


class DesktopEntryTests(unittest.TestCase):
    def test_gui_exec_can_forward_to_an_existing_headless_service(self):
        desktop = configparser.ConfigParser(interpolation=None)
        desktop.optionxform = str
        self.assertEqual(desktop.read(DESKTOP_FILE, encoding="utf-8"), [str(DESKTOP_FILE)])

        self.assertEqual(desktop.get("Desktop Entry", "Exec"), "/usr/bin/ru.abedul.python")
        self.assertEqual(desktop.get("Desktop Entry", "X-Nemo-Single-Instance"), "no")
        self.assertEqual(desktop.get("Desktop Entry", "X-Aurora-Single-Cover"), "yes")
        self.assertEqual(desktop.get("X-Application", "ExecDBus"),
                         "/usr/bin/ru.abedul.python --service")
        self.assertEqual(desktop.get("X-Application", "ExportDBusInterfaces"),
                         "ru.abedul.python")


if __name__ == "__main__":
    unittest.main()
