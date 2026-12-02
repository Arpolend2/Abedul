"""Host-side reference implementation of the proposed compilation contract.

This is not an Aurora service or a security boundary.
"""

import base64
import binascii
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import unicodedata

MAX_FILES = 512
MAX_INPUT = 8 * 1024 * 1024
MAX_PDF = 16 * 1024 * 1024
MAX_LOG = 64 * 1024
TIMEOUT = 120


class CompileError(Exception):
    pass


def _path(value):
    if not isinstance(value, str) or not value or len(value) > 1024 or value.startswith("-"):
        raise CompileError("Invalid project path.")
    parts = value.split("/")
    if any(not p or p in (".", "..") or "\\" in p
           or any(unicodedata.category(ch) == "Cc" for ch in p) for p in parts):
        raise CompileError("Invalid project path: " + value)
    if any(":" in p for p in parts):
        raise CompileError("Invalid project path: " + value)
    return parts


def _validate(root, files):
    _path(root)
    if not root.lower().endswith(".tex"):
        raise CompileError("The root document must be a .tex file.")
    if not isinstance(files, dict) or not 1 <= len(files) <= MAX_FILES:
        raise CompileError("Invalid number of project files.")
    if root not in files:
        raise CompileError("The root document is missing from the project snapshot.")
    total = 0
    names = set()
    parents = set()
    for path, data in files.items():
        parts = _path(path)
        if not isinstance(data, bytes):
            raise CompileError("Project file contents must be bytes.")
        total += len(data)
        if total > MAX_INPUT:
            raise CompileError("The project snapshot exceeds the input limit.")
        # Reject file/directory conflicts before touching the filesystem.
        folded = path.casefold()
        if folded in names:
            raise CompileError("Project paths collide on a case-insensitive filesystem.")
        names.add(folded)
        parents.update("/".join(parts[:i]).casefold() for i in range(1, len(parts)))
    if names.intersection(parents):
        raise CompileError("A project file conflicts with a directory.")


def compile_project(root, files, engine, *, engine_prefix=(), timeout=TIMEOUT):
    """Return a result with ok, pdf, log and error; pdf is bytes."""
    def failed(error, log=""):
        return {"ok": False, "pdf": b"", "log": log, "error": error}

    def decode_log(data):
        return data.decode("utf-8", "replace").encode("utf-8")[:MAX_LOG].decode("utf-8", "ignore")

    try:
        _validate(root, files)
        if not os.path.isabs(engine) or not os.path.isfile(engine):
            raise CompileError("The configured TeX engine is unavailable.")
        with tempfile.TemporaryDirectory(prefix="abedul-tex-") as directory:
            base = Path(directory)
            source = base / "source"
            output = base / "output"
            source.mkdir()
            output.mkdir()
            for name, data in files.items():
                target = source.joinpath(*_path(name))
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
            environment = {
                "HOME": str(base),
                "PATH": os.path.dirname(engine),
                "TEXMFHOME": str(base / "texmf-home"),
                "TEXMFVAR": str(base / "texmf-var"),
                "TEXMFCONFIG": str(base / "texmf-config"),
                "openin_any": "p",
                "openout_any": "p",
            }
            if os.name == "nt" and "SystemRoot" in os.environ:
                environment["SystemRoot"] = os.environ["SystemRoot"]
            command = [engine, *engine_prefix, "-no-shell-escape",
                       "-interaction=nonstopmode", "-halt-on-error",
                       "-file-line-error", "-jobname=abedul",
                       "-output-directory=" + str(output), root]
            process = subprocess.Popen(
                command, cwd=source, env=environment, stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                start_new_session=(os.name != "nt"))
            captured = bytearray()

            def drain():
                with process.stdout:
                    while True:
                        chunk = process.stdout.read(8192)
                        if not chunk:
                            break
                        remaining = MAX_LOG - len(captured)
                        if remaining > 0:
                            captured.extend(chunk[:remaining])

            reader = threading.Thread(target=drain, daemon=True)
            reader.start()
            try:
                exit_code = process.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                if os.name == "nt":
                    process.kill()
                else:
                    os.killpg(process.pid, signal.SIGKILL)
                process.wait()
                reader.join(timeout=5)
                return failed("Compilation timed out.", decode_log(captured))
            reader.join(timeout=5)
            if reader.is_alive():
                return failed("Could not finish reading the compiler output.")
            log = decode_log(captured)
            if exit_code != 0:
                return failed("TeX compilation failed (exit code %d)." % exit_code, log)
            pdf_path = output / "abedul.pdf"
            if not pdf_path.is_file():
                return failed("The compiler did not produce a PDF.", log)
            with pdf_path.open("rb") as pdf_file:
                pdf = pdf_file.read(MAX_PDF + 1)
            if len(pdf) > MAX_PDF:
                return failed("The PDF exceeds the output limit.", log)
            if not pdf.startswith(b"%PDF-"):
                return failed("The compiler output is not a PDF.", log)
            return {"ok": True, "pdf": pdf, "log": log, "error": ""}
    except (CompileError, OSError, ValueError) as error:
        return failed(str(error))


def main():
    if len(sys.argv) != 2:
        print("Usage: compiler.py /absolute/path/to/pdflatex", file=sys.stderr)
        return 2
    try:
        request = json.load(sys.stdin)
        if not isinstance(request, dict) or not isinstance(request.get("files"), dict):
            raise ValueError("Expected root and files.")
        files = {path: base64.b64decode(value, validate=True)
                 for path, value in request["files"].items()}
        result = compile_project(request.get("root"), files, sys.argv[1])
    except (ValueError, TypeError, binascii.Error) as error:
        result = {"ok": False, "pdf": b"", "log": "", "error": str(error)}
    result["pdf"] = base64.b64encode(result["pdf"]).decode("ascii")
    json.dump(result, sys.stdout, ensure_ascii=False)
    print()
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
