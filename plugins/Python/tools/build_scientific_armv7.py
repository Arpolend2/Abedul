#!/usr/bin/env python3
"""Build the ARMv7 scientific runtime independently of the RPM."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shlex
import shutil
import struct
import subprocess
import sys
import tarfile
import urllib.request
import zipfile


def run(args, *, cwd=None, env=None):
    print("+", " ".join(map(str, args)), flush=True)
    subprocess.run([str(x) for x in args], cwd=cwd, env=env, check=True)


def fetch_sources(cache):
    manifest = json.loads(Path(__file__).with_name("armv7_sources.json").read_text())
    cache.mkdir(parents=True, exist_ok=True)
    for name, (url, expected) in manifest.items():
        path = cache / name
        if not path.exists():
            temporary = cache / (name + ".download")
            with urllib.request.urlopen(url, timeout=120) as source, temporary.open("wb") as target:
                shutil.copyfileobj(source, target)
            temporary.replace(path)
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest != expected:
            raise RuntimeError("Checksum mismatch: " + str(path))
    return manifest


def inside(path, root):
    return os.path.commonpath((str(path), str(root))) == str(root)


def extract_tar(archive, destination):
    destination.mkdir(parents=True, exist_ok=True)
    root = destination.resolve()
    with tarfile.open(archive, "r:gz") as source:
        for member in source.getmembers():
            path = (root / member.name).resolve()
            if not inside(path, root) or member.isdev() or member.isfifo():
                raise ValueError("Unsafe tar member: " + member.name)
            if member.issym() or member.islnk():
                base = path.parent if member.issym() else root
                if not inside((base / member.linkname).resolve(), root):
                    raise ValueError("Unsafe tar link: " + member.name)
        source.extractall(root)


def extract_wheel(archive, destination):
    with zipfile.ZipFile(archive) as source:
        for name in source.namelist():
            path = Path(name)
            if path.is_absolute() or ".." in path.parts or "\\" in name:
                raise ValueError("Unsafe wheel member: " + name)
        source.extractall(destination)


def write_executable(path, content):
    path.write_text(content)
    path.chmod(0o755)


def check_arm_elf(path, readelf):
    with path.open("rb") as file:
        header = file.read(52)
    if header[:4] != b"\x7fELF":
        return False
    if len(header) < 52 or header[4:6] != b"\x01\x01":
        raise ValueError("Not a little-endian 32-bit ELF: " + str(path))
    machine = struct.unpack_from("<H", header, 18)[0]
    flags = struct.unpack_from("<I", header, 36)[0]
    if machine != 40 or not flags & 0x400:
        raise ValueError("Not an ARM hard-float ELF: " + str(path))
    attributes = subprocess.check_output([readelf, "-A", str(path)], text=True)
    for line in attributes.splitlines():
        if "Tag_CPU_arch:" in line and line.split(":")[-1].strip() not in {
            "v4", "v4T", "v5T", "v5TE", "v5TEJ", "v6", "v6K", "v6T2", "v7"
        }:
            raise ValueError("Unsupported ARM CPU architecture: " + str(path) + ": " + line.strip())
    return True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cpython", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--cc", required=True)
    parser.add_argument("--cxx", required=True)
    parser.add_argument("--sysroot", type=Path, required=True)
    parser.add_argument("--qemu", type=Path, required=True)
    parser.add_argument("--readelf", required=True)
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        raise RuntimeError("This recipe requires an x86_64 Linux build host.")
    if args.jobs < 1:
        raise ValueError("--jobs must be positive")
    if hashlib.sha256(args.cpython.read_bytes()).hexdigest() != \
            "0aeb5d229f6be208a4912fe3c20a3f4fefd79cc5208c0b6754689e777ea37a54":
        raise RuntimeError("The CPython archive is not the pinned ARMv7 runtime.")
    work = args.work.resolve()
    output = args.output.resolve()
    if work.exists() or output.exists():
        raise RuntimeError("Work and output paths must not exist.")
    work.mkdir(parents=True)
    output.mkdir(parents=True)
    cache = args.cache.resolve()
    manifest = fetch_sources(cache)
    sources = work / "sources"
    sources.mkdir()
    for name in ("Python-3.11.9.tgz", "numpy-2.4.6.tar.gz",
                 "matplotlib-3.10.8.tar.gz", "contourpy-1.3.3.tar.gz",
                 "kiwisolver-1.5.1.tar.gz", "pillow-13.0.0.tar.gz",
                 "libjpeg-turbo-3.0.0.tar.gz"):
        extract_tar(cache / name, sources)
    target_python = work / "target-python"
    extract_tar(args.cpython, target_python)
    check_arm_elf(target_python / "bin/python3.11", args.readelf)
    tools = work / "build-tools"
    tools.mkdir()
    for name in sorted(manifest):
        if name.endswith(".whl"):
            extract_wheel(cache / name, tools)

    host = work / "host-python"
    host_source = sources / "Python-3.11.9"
    host_env = os.environ.copy()
    for name in ("CC", "CXX", "AR", "AS", "LD", "RANLIB", "NM", "STRIP",
                 "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "PKG_CONFIG",
                 "PKG_CONFIG_LIBDIR", "PKG_CONFIG_SYSROOT_DIR", "PYTHONHOME",
                 "PYTHONPATH", "_PYTHON_SYSCONFIGDATA_NAME", "CROSS_COMPILE"):
        host_env.pop(name, None)
    run([host_source / "configure", "--prefix=" + str(host), "--without-ensurepip"],
        cwd=host_source, env=host_env)
    run(["make", "-j", args.jobs], cwd=host_source, env=host_env)
    run(["make", "altinstall"], cwd=host_source, env=host_env)
    host_python = host / "bin/python3.11"
    (work / "python3").symlink_to(host_python)
    env = os.environ.copy()
    env.pop("PYTHONHOME", None)
    env["PATH"] = str(host / "bin") + os.pathsep + str(work) + os.pathsep + env.get("PATH", "")
    env["PYTHONPATH"] = str(tools)
    env["PKG_CONFIG_LIBDIR"] = os.pathsep.join(
        str(args.sysroot / item) for item in ("usr/lib/pkgconfig", "usr/share/pkgconfig"))
    env["PKG_CONFIG_SYSROOT_DIR"] = str(args.sysroot)
    python_binary = target_python / "bin/python3.11"
    qemu = str(args.qemu.resolve())
    target_prefix = [qemu, "-L", str(args.sysroot), "-E", "PYTHONHOME=" + str(target_python),
                     "-E", "LD_LIBRARY_PATH=" + str(target_python / "lib"), str(python_binary)]
    marker = "armv7-python-probe"
    dummy = None
    for extra in ([], ["dummy"]):
        trial = subprocess.run(target_prefix + extra + ["-c", "print(%r)" % marker],
                               env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if trial.returncode == 0 and trial.stdout.strip() == marker:
            dummy = extra
            break
    if dummy is None:
        raise RuntimeError("QEMU cannot execute the pinned ARMv7 CPython.")
    target = work / "target-python-wrapper"
    write_executable(target, "#!/bin/sh\nexec " +
                     " ".join(shlex.quote(x) for x in target_prefix + dummy) + ' "$@"\n')
    cython = work / "cython"
    write_executable(cython, "#!/bin/sh\nexec " + shlex.quote(str(host_python)) + " " +
                     shlex.quote(str(tools / "cython.py")) + ' "$@"\n')
    pkg = work / "target-pkg-config"
    pkg_config = shutil.which("pkg-config")
    if not pkg_config:
        raise RuntimeError("pkg-config is required")
    write_executable(pkg, "#!/bin/sh\ncase \"$*\" in *pybind11*) "
                     "export PKG_CONFIG_LIBDIR=" +
                     shlex.quote(str(tools / "pybind11/share/pkgconfig")) +
                     "; unset PKG_CONFIG_SYSROOT_DIR;; esac\nexec " +
                     shlex.quote(pkg_config) + ' "$@"\n')
    cross = work / "cross.txt"
    cross.write_text(
        "[binaries]\nc = '{}'\ncpp = '{}'\npython = '{}'\npkg-config = '{}'\n"
        "[host_machine]\nsystem = 'linux'\ncpu_family = 'arm'\ncpu = 'armv7'\n"
        "endian = 'little'\n[properties]\nneeds_exe_wrapper = true\n"
        "longdouble_format = 'IEEE_DOUBLE_LE'\n".format(
            args.cc, args.cxx, target, pkg))
    meson = [host_python, "-m", "mesonbuild.mesonmain"]
    stage = work / "stage"
    stage_env = env.copy()
    stage_env["DESTDIR"] = str(stage)
    for project, options in (
        ("numpy-2.4.6", ["-Dblas=none", "-Dlapack=none", "-Dallow-noblas=true",
                          "-Ddisable-highway=true", "-Dcpu-dispatch=none"]),
        ("matplotlib-3.10.8", ["-Dsystem-freetype=true", "-Db_lto=false",
                               "--wrap-mode=nodownload"]),
        ("contourpy-1.3.3", []),
    ):
        source = sources / project
        project_meson = ([host_python, source / "vendored-meson/meson/meson.py"]
                         if project.startswith("numpy") else meson)
        if project.startswith("matplotlib"):
            packagecache = source / "subprojects/packagecache"
            packagecache.mkdir(exist_ok=True)
            shutil.copy2(cache / "qhull-8.0.2.tgz", packagecache)
        build = work / (project + "-build")
        run(project_meson + ["setup", build, source, "--cross-file", cross,
                             "--buildtype=release", "-Dpython.bytecompile=0"] + options, env=env)
        run(["ninja", "-C", build, "-j", args.jobs], env=env)
        run(project_meson + ["install", "-C", build, "--no-rebuild"], env=stage_env)

    jpeg_source = sources / "libjpeg-turbo-3.0.0"
    jpeg_build, jpeg = work / "jpeg-build", work / "jpeg"
    run(["cmake", "-S", jpeg_source, "-B", jpeg_build, "-G", "Ninja",
         "-DCMAKE_SYSTEM_NAME=Linux", "-DCMAKE_SYSTEM_PROCESSOR=arm",
         "-DCMAKE_C_COMPILER=" + args.cc, "-DCMAKE_INSTALL_PREFIX=" + str(jpeg),
         "-DCMAKE_INSTALL_LIBDIR:STRING=lib",
         "-DCMAKE_SKIP_RPATH=ON",
         "-DENABLE_SHARED=1", "-DENABLE_STATIC=0", "-DWITH_SIMD=0"], env=env)
    run(["ninja", "-C", jpeg_build, "-j", args.jobs], env=env)
    run(["ninja", "-C", jpeg_build, "install"], env=env)

    setup_env = env.copy()
    setup_env.update({
        "CC": args.cc, "CXX": args.cxx, "LDSHARED": args.cc + " -shared",
        "CFLAGS": "-I" + str(target_python / "include/python3.11"),
        "CPPFLAGS": "-I" + str(target_python / "include/python3.11"),
        "LDFLAGS": "-L" + str(args.sysroot / "usr/lib"),
        "JPEG_ROOT": str(jpeg), "ZLIB_ROOT": str(args.sysroot / "usr"),
    })
    kiwi_build, pillow_build = work / "kiwi-build", work / "pillow-build"
    run([target, "setup.py", "build_ext", "--build-lib", kiwi_build],
        cwd=sources / "kiwisolver-1.5.1", env=setup_env)
    run([target, "setup.py", "build_clib", "build_ext", "--build-lib", pillow_build,
         "--pillow-configuration=platform-guessing=disable"],
        cwd=sources / "pillow-13.0.0", env=setup_env)
    site = stage / "usr/local/lib/python3.11/site-packages"
    shutil.copytree(sources / "kiwisolver-1.5.1/py/kiwisolver", site / "kiwisolver")
    for path in (kiwi_build / "kiwisolver").glob("*.so"):
        shutil.copy2(path, site / "kiwisolver")
    shutil.copytree(sources / "pillow-13.0.0/src/PIL", site / "PIL")
    for path in (pillow_build / "PIL").glob("*.so"):
        shutil.copy2(path, site / "PIL")
    extract_wheel(cache / "fonttools-4.68.0-py3-none-any.whl", site)
    for project, dist in (("numpy-2.4.6", "numpy-2.4.6"),
                          ("matplotlib-3.10.8", "matplotlib-3.10.8"),
                          ("contourpy-1.3.3", "contourpy-1.3.3"),
                          ("kiwisolver-1.5.1", "kiwisolver-1.5.1"),
                          ("pillow-13.0.0", "pillow-13.0.0")):
        metadata = site / (dist + ".dist-info")
        metadata.mkdir()
        shutil.copy2(sources / project / "PKG-INFO", metadata / "METADATA")
    for directory, dirs, files in os.walk(site, topdown=True):
        for name in list(dirs):
            if name in ("test", "tests", "__pycache__"):
                shutil.rmtree(Path(directory) / name)
                dirs.remove(name)
        for name in files:
            if name.endswith(".pyc"):
                (Path(directory) / name).unlink()
    shutil.copytree(site, output / "site-packages")
    (output / "lib").mkdir()
    shutil.copy2((jpeg / "lib/libjpeg.so.62").resolve(), output / "lib/libjpeg.so.62")
    freetype = args.sysroot / "usr/lib/libfreetype.so.6"
    libpng = args.sysroot / "usr/lib/libpng16.so.16"
    atomic = Path(subprocess.check_output(
        [args.cc, "-print-file-name=libatomic.so.1"], text=True).strip())
    for library in (freetype, libpng, atomic):
        if not library.is_file():
            raise RuntimeError("Missing ARMv7 runtime library: " + str(library))
        shutil.copy2(library.resolve(), output / "lib" / library.name)
    licenses = output / "licenses"
    for license_dir, names in (
            (args.sysroot / "usr/share/licenses/freetype-2.13.3+git1",
             ("FTL.TXT", "GPLv2.TXT", "LICENSE.TXT")),
            (args.sysroot / "usr/share/licenses/libpng-1.6.54", ("LICENSE",)),
            (args.sysroot / "usr/share/licenses/gcc-12.3.1+git3",
             ("COPYING.RUNTIME",))):
        for path in license_dir.iterdir():
            if path.is_file() and path.name in names:
                destination = licenses / license_dir.name / path.name
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, destination)
    for project in ("numpy-2.4.6", "matplotlib-3.10.8", "contourpy-1.3.3",
                    "kiwisolver-1.5.1", "pillow-13.0.0", "libjpeg-turbo-3.0.0"):
        source = sources / project
        for path in source.rglob("*"):
            if path.is_file() and (path.name.startswith(("LICENSE", "COPYING"))
                                   or path.name == "README.ijg"):
                destination = licenses / project / path.relative_to(source)
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, destination)
    qhull_license = sources / "matplotlib-3.10.8/subprojects/qhull-8.0.2/COPYING.txt"
    shutil.copy2(qhull_license, licenses / "matplotlib-3.10.8/QHULL-COPYING.txt")
    count = 0
    for path in output.rglob("*"):
        if path.is_file() and check_arm_elf(path, args.readelf):
            count += 1
    if not count:
        raise RuntimeError("No ARM ELF files produced")
    print("Validated {} ARMv7 hard-float ELF files".format(count))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
