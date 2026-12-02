import os
from pathlib import Path
import sys
import tempfile
import unittest

from compiler import MAX_INPUT, MAX_LOG, compile_project


FAKE_ENGINE = r'''
import os
import sys
import time
mode = sys.argv[1]
out = next(a.split("=", 1)[1] for a in sys.argv if a.startswith("-output-directory="))
assert "-no-shell-escape" in sys.argv
assert os.environ["openin_any"] == "p"
assert os.environ["openout_any"] == "p"
if mode == "timeout":
    time.sleep(2)
elif mode == "error":
    print("! LaTeX Error: missing package")
    sys.exit(1)
elif mode == "log":
    print("x" * 100000)
    open(os.path.join(out, "abedul.pdf"), "wb").write(b"%PDF-1.4\n")
elif mode == "invalid":
    open(os.path.join(out, "abedul.pdf"), "wb").write(b"not a pdf")
elif mode == "large":
    open(os.path.join(out, "abedul.pdf"), "wb").write(b"%PDF-" + b"x" * (16 * 1024 * 1024))
elif mode == "success":
    assert open("chapter/part.tex", "rb").read() == b"chapter"
    open(os.path.join(out, "abedul.pdf"), "wb").write(b"%PDF-1.4\n")
'''


class CompilerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.engine = Path(self.tmp.name) / "fake_engine.py"
        self.engine.write_text(FAKE_ENGINE, encoding="utf-8")
        self.files = {"main.tex": b"test", "chapter/part.tex": b"chapter"}

    def run_engine(self, mode, root="main.tex", files=None, timeout=5):
        return compile_project(root, self.files if files is None else files,
                               sys.executable, engine_prefix=(str(self.engine), mode),
                               timeout=timeout)

    def test_success_and_pdf_return(self):
        result = self.run_engine("success")
        self.assertTrue(result["ok"])
        self.assertEqual(result["pdf"], b"%PDF-1.4\n")
        self.assertEqual(result["error"], "")

    def test_failure_retains_compiler_diagnostic_without_pdf(self):
        result = self.run_engine("error")
        self.assertFalse(result["ok"])
        self.assertEqual(result["pdf"], b"")
        self.assertIn("missing package", result["log"])
        self.assertIn("exit code 1", result["error"])

    def test_timeout_and_bad_pdf(self):
        self.assertIn("timed out", self.run_engine("timeout", timeout=0.1)["error"])
        self.assertIn("not a PDF", self.run_engine("invalid")["error"])
        self.assertIn("output limit", self.run_engine("large")["error"])

    def test_log_is_bounded(self):
        result = self.run_engine("log")
        self.assertTrue(result["ok"])
        self.assertEqual(len(result["log"]), MAX_LOG)

    def test_rejects_bad_snapshot(self):
        for files in ({"../main.tex": b"x"}, {"main.tex": b"x", "a/../b": b"x"},
                      {"main.tex": b"x", "a\nb": b"x"},
                      {"main.tex": b"x", "a": b"x", "a/b": b"x"},
                      {"main.tex": b"x", "A": b"x", "a/b": b"x"},
                      {"main.tex": b"x", "MAIN.TEX": b"x"},
                      {"main.tex": b"x" * (MAX_INPUT + 1)}):
            with self.subTest(files=list(files)):
                self.assertFalse(self.run_engine("success", files=files)["ok"])
        self.assertFalse(self.run_engine("success", root="missing.tex")["ok"])
        self.assertFalse(self.run_engine("success", root="a.pdf", files={"a.pdf": b"x"})["ok"])
        self.assertFalse(self.run_engine("success", root="-shell-escape.tex",
                                         files={"-shell-escape.tex": b"x"})["ok"])

    def test_missing_engine(self):
        result = compile_project("main.tex", self.files,
                                 os.path.join(self.tmp.name, "missing"))
        self.assertFalse(result["ok"])
        self.assertIn("unavailable", result["error"])

    @unittest.skipUnless(os.environ.get("ABEDUL_TEST_PDFLATEX"), "No real TeX engine selected")
    def test_real_tex_pdf_and_error(self):
        engine = os.environ["ABEDUL_TEST_PDFLATEX"]
        valid = b"\\documentclass{article}\n\\begin{document}\nHello\n\\end{document}\n"
        invalid = b"\\documentclass{article}\n\\begin{document}\n\\undefinedcommand\n\\end{document}\n"
        success = compile_project("main.tex", {"main.tex": valid}, engine)
        self.assertTrue(success["ok"], success["error"] + "\n" + success["log"])
        self.assertTrue(success["pdf"].startswith(b"%PDF-"))
        failure = compile_project("main.tex", {"main.tex": invalid}, engine)
        self.assertFalse(failure["ok"])
        self.assertEqual(failure["pdf"], b"")
        self.assertIn("Undefined control sequence", failure["log"])


if __name__ == "__main__":
    unittest.main()
