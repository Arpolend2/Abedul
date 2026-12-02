import os
import pathlib
import stat
import sys
import tarfile
import zipfile


def write_member(archive, name, destination, executable=False):
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    with archive.extractfile(name) as source, open(destination, "wb") as target:
        while True:
            data = source.read(1024 * 1024)
            if not data:
                break
            target.write(data)
    if executable:
        os.chmod(destination, os.stat(destination).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


def prepare(python_archive, ssl_archive, ffi_archive, decimal_archive, sqlite_archive, xz_archive, output, wheels):
    os.makedirs(output, exist_ok=True)
    with tarfile.open(python_archive, "r:gz") as archive:
        for source, target, executable in (
            ("bin/python3.11", "bin/python3.11", True),
            ("lib/libpython3.11.so.1.0", "lib/libpython3.11.so.1.0", False),
            ("licenses/LICENSE", "licenses/Python-LICENSE", False),
        ):
            write_member(archive, source, os.path.join(output, target), executable)
        prefix = "lib/python3.11/"
        dynamic = prefix + "lib-dynload/"
        with zipfile.ZipFile(os.path.join(output, "lib", "python311.zip"), "w",
                             compression=zipfile.ZIP_DEFLATED) as library:
            for member in archive:
                if not member.isfile() or not member.name.startswith(prefix):
                    continue
                relative = member.name[len(prefix):]
                parts = relative.split("/")
                if (any(part in ("__pycache__", "test", "tests", "ensurepip") for part in parts)
                        or relative.endswith(".pyc")):
                    continue
                if member.name.startswith(dynamic):
                    excluded = ("_crypt.", "_curses.", "_curses_panel.", "_gdbm.", "_uuid.", "readline.")
                    if member.name.endswith(".so") and not os.path.basename(member.name).startswith(excluded):
                        write_member(archive, member.name, os.path.join(output, member.name))
                elif not member.name.startswith(prefix + "site-packages/"):
                    with archive.extractfile(member) as source:
                        library.writestr(relative, source.read())

    for path, mappings in (
        (ssl_archive, [("lib/libssl.so.3", "lib/libssl.so.3"),
                       ("lib/libcrypto.so.3", "lib/libcrypto.so.3"),
                       ("licenses/LICENSE.txt", "licenses/OpenSSL-LICENSE")]),
        (ffi_archive, [("lib/libffi.so", "lib/libffi.so"), ("licenses/LICENSE", "licenses/libffi-LICENSE")]),
        (decimal_archive, [("lib/libmpdec.so.2.5.1", "lib/libmpdec.so.3"),
                           ("licenses/LICENSE.txt", "licenses/mpdecimal-LICENSE")]),
        (sqlite_archive, [("lib/libsqlite3.so", "lib/libsqlite3.so"),
                          ("licenses/LICENSE", "licenses/sqlite-LICENSE")]),
        (xz_archive, [("lib/liblzma.so.5.8.1", "lib/liblzma.so.5"),
                      ("licenses/COPYING", "licenses/xz-LICENSE")]),
    ):
        with tarfile.open(path, "r:gz") as archive:
            for source, target in mappings:
                write_member(archive, source, os.path.join(output, target))

    site = os.path.join(output, "lib", "site-packages")
    for wheel in wheels:
        with zipfile.ZipFile(wheel) as archive:
            for member in archive.infolist():
                path = pathlib.PurePosixPath(member.filename)
                if member.is_dir():
                    continue
                if (path.is_absolute() or "\\" in member.filename
                        or any(part in ("", ".", "..") for part in path.parts)):
                    raise ValueError("Unsafe wheel member: " + member.filename)
                if (path.parts[0].endswith(".data") or
                        any(part in ("test", "tests", "__pycache__") for part in path.parts) or
                        member.filename.endswith(".pyc")):
                    continue
                destination = os.path.join(site, *path.parts)
                os.makedirs(os.path.dirname(destination), exist_ok=True)
                with archive.open(member) as source, open(destination, "wb") as target:
                    while True:
                        data = source.read(1024 * 1024)
                        if not data:
                            break
                        target.write(data)


if __name__ == "__main__":
    if len(sys.argv) < 9:
        sys.exit("Usage: prepare_runtime.py CPYTHON OPENSSL LIBFFI MPDECIMAL SQLITE XZ OUTPUT WHEEL...")
    prepare(*sys.argv[1:8], sys.argv[8:])
