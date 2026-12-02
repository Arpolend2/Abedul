import ctypes
import errno
import os
import platform
import shutil
import socket
import subprocess
import sys
import tempfile
import time
import unittest


class SockFilter(ctypes.Structure):
    _fields_ = [("code", ctypes.c_ushort), ("jt", ctypes.c_ubyte),
                ("jf", ctypes.c_ubyte), ("k", ctypes.c_uint)]


class SockFprog(ctypes.Structure):
    _fields_ = [("len", ctypes.c_ushort), ("filter", ctypes.POINTER(SockFilter))]


def block_landlock_create():
    # Simulate a kernel without Landlock while leaving the other syscalls intact.
    instructions = (SockFilter * 4)(
        SockFilter(0x20, 0, 0, 0),
        SockFilter(0x15, 0, 1, 444),
        SockFilter(0x06, 0, 0, 0x00050000 | errno.ENOSYS),
        SockFilter(0x06, 0, 0, 0x7fff0000),
    )
    program = SockFprog(len(instructions), instructions)
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(38, 1, 0, 0, 0) != 0:
        raise OSError(ctypes.get_errno(), "PR_SET_NO_NEW_PRIVS")
    if libc.prctl(22, 2, ctypes.byref(program)) != 0:
        raise OSError(ctypes.get_errno(), "PR_SET_SECCOMP")


def block_filter_installation():
    syscall_numbers = {"x86_64": 157, "aarch64": 167, "armv7l": 172}
    nr = syscall_numbers[platform.machine()]
    instructions = (SockFilter * 6)(
        SockFilter(0x20, 0, 0, 0),
        SockFilter(0x15, 0, 3, nr),
        SockFilter(0x20, 0, 0, 16),
        SockFilter(0x15, 0, 1, 22),
        SockFilter(0x06, 0, 0, 0x00050000 | errno.EPERM),
        SockFilter(0x06, 0, 0, 0x7fff0000),
    )
    program = SockFprog(len(instructions), instructions)
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(38, 1, 0, 0, 0) != 0:
        raise OSError(ctypes.get_errno(), "PR_SET_NO_NEW_PRIVS")
    if libc.prctl(22, 2, ctypes.byref(program)) != 0:
        raise OSError(ctypes.get_errno(), "PR_SET_SECCOMP")


def launcher_environment():
    environment = os.environ.copy()
    environment.pop("ABEDUL_TEXMFHOME_ROOT", None)
    environment["ABEDUL_LAUNCHER_PARENT_PID"] = str(os.getpid())
    return environment


@unittest.skipUnless(os.environ.get("ABEDUL_TEST_SANDBOX"),
                     "No experimental sandbox launcher selected")
class SandboxLauncherTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.runtime = os.path.join(self.temporary.name, "runtime")
        self.tex = os.path.join(self.temporary.name, "tex")
        self.work = os.path.join(self.temporary.name, "work")
        os.mkdir(self.runtime)
        os.mkdir(self.tex)
        os.mkdir(self.work)
        self.engine = os.path.join(self.runtime, "engine")
        shutil.copy2("/bin/true", self.engine)

    def launch(self, runtime=None, tex=None, work=None, engine=None, preexec_fn=None):
        return subprocess.run(
            [os.environ["ABEDUL_TEST_SANDBOX"], runtime or self.runtime,
             tex or self.tex, work or self.work, engine or self.engine],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10,
            preexec_fn=preexec_fn, env=launcher_environment(),
        )

    def test_allowed_engine_runs(self):
        result = self.launch()
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_missing_landlock_fails_closed(self):
        result = self.launch(preexec_fn=block_landlock_create)
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn(b"Landlock ABI 3", result.stderr)

    def test_outer_launcher_runs_without_landlock(self):
        launcher = os.environ.get("ABEDUL_TEST_OUTER_SANDBOX")
        if not launcher:
            self.skipTest("No outer-sandbox launcher selected")
        result = subprocess.run(
            [launcher, self.runtime, self.tex, self.work, self.engine], stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, timeout=10, preexec_fn=block_landlock_create,
            env=launcher_environment(),
        )
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_missing_seccomp_fails_closed(self):
        result = self.launch(preexec_fn=block_filter_installation)
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn(b"Cannot enable syscall isolation", result.stderr)

    def test_network_ipc_and_inherited_socket_are_blocked(self):
        probe = os.environ.get("ABEDUL_TEST_SANDBOX_PROBE")
        if not probe:
            self.skipTest("No sandbox probe selected")
        shutil.copy2(probe, self.engine)
        peer, inherited = socket.socketpair()
        self.addCleanup(peer.close)
        self.addCleanup(inherited.close)
        input_peer, input_socket = socket.socketpair()
        self.addCleanup(input_peer.close)
        self.addCleanup(input_socket.close)
        input_peer.sendall(b"x")
        private_file = tempfile.TemporaryFile()
        self.addCleanup(private_file.close)
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM):
            pass
        busy = os.path.join(self.work, "abedul.synctex(busy)")
        with open(busy, "wb") as file:
            file.write(b"synthetic")
        result = subprocess.run(
            [os.environ["ABEDUL_TEST_SANDBOX"], self.runtime, self.tex, self.work, self.engine,
             str(inherited.fileno()), str(private_file.fileno()), busy],
            stdin=input_socket, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10,
            pass_fds=(inherited.fileno(), private_file.fileno()), env=launcher_environment(),
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(b"Network and IPC calls blocked", result.stdout)
        with open(busy, "rb") as file:
            self.assertEqual(file.read(), b"synthetic")

    def test_socket_output_is_rejected(self):
        peer, output = socket.socketpair()
        self.addCleanup(peer.close)
        self.addCleanup(output.close)
        result = subprocess.run(
            [os.environ["ABEDUL_TEST_SANDBOX"], self.runtime, self.tex, self.work, self.engine],
            stdout=output, stderr=subprocess.PIPE, timeout=10, env=launcher_environment(),
        )
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn(b"Unsafe compiler output descriptor", result.stderr)

    def test_engine_stops_when_parent_dies(self):
        probe = os.environ.get("ABEDUL_TEST_SANDBOX_PROBE")
        if not probe:
            self.skipTest("No sandbox probe selected")
        shutil.copy2(probe, self.engine)
        helper = (
            "import os,subprocess,sys,time\n"
            "env=os.environ.copy();env['ABEDUL_LAUNCHER_PARENT_PID']=str(os.getpid())\n"
            "p=subprocess.Popen(sys.argv[1:]+['--parent-exit'],"
            "stdout=subprocess.PIPE,stderr=subprocess.PIPE,env=env)\n"
            "assert p.stdout.readline()==b'ready\\n'\n"
            "print(p.pid,flush=True)\n"
            "time.sleep(30)\n"
        )
        parent = subprocess.Popen(
            [sys.executable, "-c", helper, os.environ["ABEDUL_TEST_SANDBOX"],
             self.runtime, self.tex, self.work, self.engine],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        )
        self.addCleanup(parent.stdout.close)
        self.addCleanup(parent.stderr.close)
        self.addCleanup(lambda: parent.poll() is None and parent.kill())
        line = parent.stdout.readline()
        self.assertTrue(line, parent.stderr.read() if parent.poll() is not None else b"")
        pid = int(line)
        parent.kill()
        parent.wait(timeout=5)
        terminated = False
        try:
            for _ in range(50):
                try:
                    with open("/proc/%d/stat" % pid) as stat:
                        state = stat.read().split(") ", 1)[1][0]
                except FileNotFoundError:
                    terminated = True
                    return
                if state == "Z":
                    terminated = True
                    return
                time.sleep(0.1)
            self.fail("Engine survived the parent process")
        finally:
            if not terminated:
                try:
                    os.kill(pid, 9)
                except ProcessLookupError:
                    pass

    def test_file_output_is_rejected(self):
        with tempfile.TemporaryFile() as output:
            result = subprocess.run(
                [os.environ["ABEDUL_TEST_SANDBOX"], self.runtime, self.tex, self.work, self.engine],
                stdout=output, stderr=subprocess.PIPE, timeout=10, env=launcher_environment(),
            )
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn(b"Unsafe compiler output descriptor", result.stderr)

    def test_engine_outside_private_runtime_is_rejected(self):
        result = self.launch(engine="/bin/true")
        self.assertEqual(result.returncode, 2, result.stderr)
        self.assertIn(b"outside the private runtime directory", result.stderr)

    def test_missing_or_wrong_parent_is_rejected(self):
        for value in (None, "1", "invalid", str(os.getpid() + 1)):
            environment = launcher_environment()
            if value is None:
                del environment["ABEDUL_LAUNCHER_PARENT_PID"]
            else:
                environment["ABEDUL_LAUNCHER_PARENT_PID"] = value
            result = subprocess.run(
                [os.environ["ABEDUL_TEST_SANDBOX"], self.runtime, self.tex, self.work, self.engine],
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10, env=environment,
            )
            self.assertEqual(result.returncode, 2, result.stderr)
            self.assertIn(b"parent exit", result.stderr)

    def test_overlapping_directories_are_rejected(self):
        cases = ((self.runtime, self.tex, self.tex),
                 (self.runtime, self.tex, self.temporary.name),
                 (self.temporary.name, self.tex, self.work),
                 (self.runtime, self.runtime, self.work))
        for runtime, tex, work in cases:
            with self.subTest(runtime=runtime, tex=tex, work=work):
                result = self.launch(runtime=runtime, tex=tex, work=work)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn(b"overlap", result.stderr)


if __name__ == "__main__":
    unittest.main()
