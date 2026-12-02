import pathlib
import struct
import sys


def check_file(path, page_size, armv7=False):
    with path.open("rb") as binary:
        header = binary.read(64)
        if header[:4] != b"\x7fELF":
            return False
        if armv7:
            if len(header) < 52 or header[4:6] != b"\x01\x01":
                raise ValueError("{}: expected a little-endian 32-bit ELF".format(path))
            fields = struct.unpack("<16sHHIIIIIHHHHHH", header[:52])
            if fields[2] != 40 or not fields[7] & 0x400:
                raise ValueError("{}: expected ARM hard-float ELF".format(path))
            ph_format = "<IIIIIIII"
            ph_size = 32
        else:
            if len(header) != 64 or header[4:6] != b"\x02\x01":
                raise ValueError("{}: expected a little-endian 64-bit ELF".format(path))
            fields = struct.unpack("<16sHHIQQQIHHHHHH", header)
            ph_format = "<IIQQQQQQ"
            ph_size = 56
        phoff, phentsize, phnum = fields[5], fields[9], fields[10]
        if phentsize < ph_size:
            raise ValueError("{}: invalid program header size".format(path))
        for index in range(phnum):
            binary.seek(phoff + index * phentsize)
            data = binary.read(ph_size)
            if len(data) != ph_size:
                raise ValueError("{}: truncated program header".format(path))
            segment = struct.unpack(ph_format, data)
            offset, address = (segment[1], segment[2]) if armv7 else (segment[2], segment[3])
            if segment[0] == 1 and (offset - address) % page_size:
                raise ValueError("{}: LOAD segment {} is not aligned for {}-byte pages".format(
                    path, index, page_size))
    return True


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4) or (len(sys.argv) == 4 and sys.argv[3] != "--armv7"):
        sys.exit("Usage: check_elf_alignment.py DIRECTORY PAGE_SIZE [--armv7]")
    try:
        size = int(sys.argv[2])
        if size <= 0 or size & (size - 1):
            raise ValueError("PAGE_SIZE must be a positive power of two")
        count = sum(check_file(path, size, len(sys.argv) == 4)
                    for path in pathlib.Path(sys.argv[1]).rglob("*") if path.is_file())
        if not count:
            raise ValueError("No ELF files found")
    except (OSError, ValueError, struct.error) as error:
        sys.exit(str(error))
    print("Checked {} ELF files for {}-byte page alignment".format(count, size))
