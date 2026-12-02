import importlib.util
from pathlib import Path
import struct
import tempfile
import unittest


spec = importlib.util.spec_from_file_location(
    "check_elf_alignment", Path(__file__).resolve().parents[1] / "tools" / "check_elf_alignment.py")
alignment = importlib.util.module_from_spec(spec)
spec.loader.exec_module(alignment)


def elf32(machine=40, flags=0x5000400, offset=0, address=0):
    ident = b"\x7fELF\x01\x01" + bytes(10)
    header = struct.pack("<16sHHIIIIIHHHHHH", ident, 3, machine, 1, 0, 52, 0,
                         flags, 52, 32, 1, 0, 0, 0)
    segment = struct.pack("<IIIIIIII", 1, offset, address, 0, 0, 0, 0, 4096)
    return header + segment


def elf64(offset=0, address=0):
    ident = b"\x7fELF\x02\x01" + bytes(10)
    header = struct.pack("<16sHHIQQQIHHHHHH", ident, 3, 183, 1, 0, 64, 0,
                         0, 64, 56, 1, 0, 0, 0)
    segment = struct.pack("<IIQQQQQQ", 1, 0, offset, address, 0, 0, 0, 65536)
    return header + segment


class ElfAlignmentTests(unittest.TestCase):
    def test_armv7_alignment_and_abi(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "module.so"
            for content, valid in ((elf32(), True),
                                   (elf32(offset=1), False),
                                   (elf32(flags=0x5000200), False),
                                   (elf32(machine=183), False),
                                   (elf64(), False)):
                with self.subTest(valid=valid, content=content):
                    path.write_bytes(content)
                    if valid:
                        self.assertTrue(alignment.check_file(path, 4096, armv7=True))
                    else:
                        with self.assertRaises(ValueError):
                            alignment.check_file(path, 4096, armv7=True)

    def test_arm64_behavior_is_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "module.so"
            path.write_bytes(elf64())
            self.assertTrue(alignment.check_file(path, 65536))
            path.write_bytes(elf64(offset=4096))
            with self.assertRaises(ValueError):
                alignment.check_file(path, 65536)
            path.write_bytes(elf32())
            with self.assertRaises(ValueError):
                alignment.check_file(path, 65536)


if __name__ == "__main__":
    unittest.main()
