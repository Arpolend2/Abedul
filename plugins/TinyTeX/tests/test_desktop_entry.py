import configparser
import unittest
from pathlib import Path


DESKTOP_FILE = Path(__file__).resolve().parents[1] / "ru.abedul.tinytex.desktop"


class DesktopEntryTests(unittest.TestCase):
    def test_standard_start_uses_gui_exec_and_exports_the_service_separately(self):
        desktop = configparser.ConfigParser(interpolation=None)
        desktop.optionxform = str
        self.assertEqual(desktop.read(DESKTOP_FILE, encoding="utf-8"), [str(DESKTOP_FILE)])

        self.assertEqual(desktop.get("Desktop Entry", "Exec"), "/usr/bin/ru.abedul.tinytex")
        self.assertEqual(desktop.get("Desktop Entry", "X-Nemo-Single-Instance"), "no")
        self.assertEqual(desktop.get("Desktop Entry", "X-Aurora-Single-Cover"), "yes")
        self.assertEqual(desktop.get("X-Application", "ExecDBus"),
                         "/usr/bin/ru.abedul.tinytex --service")
        self.assertEqual(desktop.get("X-Application", "ExportDBusInterfaces"),
                         "ru.abedul.tinytex")
        self.assertFalse(desktop.has_option("X-Application", "Intents"))
        self.assertFalse(desktop.has_option("Desktop Entry", "Intents"))


if __name__ == "__main__":
    unittest.main()
