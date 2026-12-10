# Abedul Typst

Standalone offline Typst-to-PDF plugin for Abedul on Aurora OS ARMv7 and ARM64. This is
a separate installed application, following AbedulTinyTeX's manifest,
session D-Bus, authenticated-caller and lazy information-window architecture.
No client source is included or modified here.

## Client contract

- Installed manifest: `/usr/share/common/ru.abedul/typst/manifest.json`
  with `{"id":"ru.abedul.typst","protocol":1}`.
- Service/interface: `ru.abedul.typst`; object: `/ru/abedul/typst`.
- `Probe() -> s`: JSON with `protocol`, `ready`, `reason`, `engines`,
  `version`, `offline`, `busy`. Version is queried from the installed binary
  and checked against the pinned version. A missing, wrong-version or
  unexecutable engine does not report ready.
- `Compile(s root, a{say} files) -> (b ok, ay pdf, s log, s error)`.
  Root is a relative `.typ` path contained in the snapshot. No caller-owned
  filesystem paths or compiler options are accepted. PDF is empty on failure.
  `error` is a short stable code; readable diagnostics are in `log`.
- `ClearCache() -> (b ok, t bytesFreed, s error)` removes only cached package
  archives and regular temporary files from the private `packages/` directory.
  It rejects cleanup during another service operation or while package storage
  is locked. The standalone page shows the cache size and offers cleanup in
  the pull-down menu, with confirmation and a report of the removed byte count.
  Symlinks or unreadable cache directories make the displayed size unavailable;
  user projects and the installed compiler are not touched.
- `GetPackageProgress() -> ssstt` returns the latest state, package, detail and
  byte counts only to the connection that started the active compilation.
  Otherwise it returns empty strings and zero counts. Aurora clients use this
  method because the sandbox filters the targeted signal.
- `PackageStatus(s state, s package, s detail, t downloaded, t total)` is a
  targeted signal to the authenticated compilation caller, compatible with
  TinyTeX. States: `downloading`, `installing`, `cached`, `retrying`, `error`;
  package is `name:version`. `downloading` carries received and total network
  bytes; a total of `0` means the server did not provide a known length.
  Download progress resets to `0/0` on `installing`, and terminal error/cancel
  events reset it as well. It is never broadcast to other applications.
- `ShowWindow() -> (b ok, s error)` is for the plugin's own authenticated
  standalone instance. A RuntimeDispatcher `Start` intent also opens the
  information page. Service startup alone creates no view.
  The explicit `Intents=Start` declaration belongs to `[X-Application]`,
  together with IPC permissions, `ExecDBus` and `ExportDBusInterfaces`.
  Aurora 5.2.1's RuntimeDispatcher SDK header and
  [class reference](https://developer.auroraos.ru/doc/5.2.1/software_development/reference/system_utils/runtime_manager/library/namespaceRuntimeManager/RuntimeDispatcher)
  specify this group. RuntimeManager reads intent declarations from application
  groups, not `[Desktop Entry]`; the latter would omit the explicit Start
  handler from its launch metadata.
  The generated D-Bus activation service invokes RuntimeManager's `Start` with
  `startDBus=true`, which selects `ExecDBus` and starts `--service` without a view.
  A subsequent ordinary `Start` must reach the registered handler to create the
  first window. Single-instance mode is already the desktop default; adding
  `X-Nemo-Single-Instance=yes` is not a different activation mechanism.
  Known device limitation: after background D-Bus activation, the first icon
  tap currently does not reach the Start handler (confirmed by a passive
  capture). Correcting the intent declaration did not fix this lifecycle
  issue; it is separate from package downloading and remains under investigation.

Compile error codes: `invalid-input`, `unavailable`, `busy`, `unauthorized`,
`storage`, `launch`, `timeout`, `compile`, `output`. ShowWindow also uses
`window`; ClearCache uses `busy`, `unauthorized` and `storage`. Callers should
translate codes and display logs.

Limits: 512 snapshot files, 8 MiB aggregate input, relative path length 1024
UTF-16 units, PDF 16 MiB, log 65536 UTF-8 bytes including truncation marker,
error at most 1024 UTF-8 bytes (currently fixed ASCII codes). One job runs at a
time; wall time 110000 ms including all package downloads and compiler retries;
CPU 110 s per compiler process; address space 1 GiB; 128 descriptors.
Client D-Bus timeout should be at least 120000 ms, accounting for two 3000 ms
identity queries. The service event loop remains responsive during compilation.

## Runtime and licenses

Pinned official upstream: [typst/typst v0.15.1](https://github.com/typst/typst/releases/tag/v0.15.1).
ARMv7 asset: `typst-armv7-unknown-linux-musleabi.tar.xz`.
SHA-256: `44986312e557b9ac0f2c71d5d5156c0ad93b2da374d54c859d6c0c7c0b73709f`.
ARM64 asset: `typst-aarch64-unknown-linux-musl.tar.xz`.
SHA-256: `5aa8d74a3d906e60ea12a66ac2f37f8eef1b14cbad7182a745e393a10c23dcee`.
The checksums are pinned against GitHub's release-asset digests, and CMake
verifies cached and downloaded archives before extraction. Packaging targets
ARMv7 and ARM64 only; there is no device-side installer,
update command, executable selected from PATH, or runtime download.
The RPM comment/note stripping hook is disabled so the already-stripped official
Typst executable remains byte-for-byte identical to the pinned release.
Executables are installed under `/usr/libexec/ru.abedul.typst/` (launcher and
`runtime/typst`); the application derives this directory relative to its own
`bin` directory so versioned application mounts remain supported. Runtime
license files remain under `/usr/share/ru.abedul.typst/runtime/`.
The launcher icon uses the original Abedul leaf/background with the genuine
cropped white typst wordmark on its blue/teal background from the user-provided
artwork, without the formula region. The wordmark panel has rounded corners
matching the banner style, with no hexagonal badge, white surround or red outline;
the lettering is not recreated with a font.
It is provided as PNG at 86, 108, 128 and 172 pixels; the SVG embeds the original
Abedul artwork so it has no external image dependencies.

The official static musl ELFs avoid a newer glibc dependency on Aurora. The
ARMv7 binary uses the `musleabi` calling convention and does not link to Aurora
application libraries; its bundled runtime is independent of the hard-float
ABI used by the ARMv7hl application.
The wrapper/launcher still use Aurora's native Qt and libc. Release `LICENSE`,
`NOTICE` and `README.md` are preserved next to the executable. The separate
typst-assets v0.15.1 font NOTICE and complete LPPL-1.3c license are also
downloaded with pinned SHA-256 checks and installed. Embedded font licenses
include OFL-1.1, GUST/LPPL and the DejaVu/Bitstream terms. Typst is Apache-2.0;
see the bundled notices for upstream attribution. New wrapper code and the adapted TinyTeX
snapshot/identity/launcher patterns use the project's GPL-3.0-only license.
This project is not an official Typst product.

## Offline and isolation

Compilation uses Typst's embedded Libertinus, New Computer Modern and DejaVu
fonts. Project fonts are scanned inside the snapshot only; system fonts are
disabled for reproducibility. Images, bibliography and local imports must be
included in the snapshot. Missing fixed-version `@preview` packages are fetched
automatically by the service from
`https://packages.typst.org/preview/{name}-{version}.tar.gz`, the official
registry used by the pinned upstream CLI. The compiler itself still cannot use
the network. After each verified package, compilation is retried; this resolves
transitive dependencies without guessing imports from source text. No latest
version/index lookup, custom registry, redirect or executable download is used.
Package names are bounded ASCII identifiers; versions are three fixed numeric
components. Other namespaces must be vendored using local imports.

Verified archives are saved atomically in the application's persistent data
directory (`packages/`), protected by a cache lock. Subsequent jobs revalidate
and extract the same archives into their own private package tree and work
offline. The standalone page can clear this persistent package cache after
confirmation and reports its freed size. Per-compilation temporary directories
are removed automatically when each job ends. No partial archive is a cache hit.
TLS certificate checks are retained;
the registry does not supply independent signed package checksums. The gzip CRC,
tar header checksums, safe entry paths, manifest identity and entrypoint are
checked before caching; cached corruption is reported explicitly.

Limits: 32 distinct packages per compilation, 20 seconds per download within
the unchanged total deadline, 8 MiB per compressed archive, 32 MiB decompressed
tar and 4096 headers per package, 32 MiB compressed / 128 MiB expanded per job.
The persistent cache is bounded to 128 MiB / 512 archives; a full cache is an
explicit error, not silent eviction. USTAR and GNU regular files/directories
(including bounded long filenames) are supported; links, devices, sparse files,
PAX metadata, unsafe/duplicate paths and trailing archive content are rejected.
All package contents, including their licenses and Wasm assets, are retained.
Network, HTTP, archive and storage failures have readable log diagnostics.
`offline:true` in Probe means local/cached compilation remains available
without Internet, not that first-time package acquisition never uses it.

Only `compile --format pdf` is exposed, with fixed `--root`, package paths,
single-job mode and plain diagnostics. Each job gets a private temporary
directory and an empty environment. Input paths reject traversal, collisions,
option injection and controls. No symlinks can be supplied through the snapshot
API; the launcher also rejects symlinks and special files in its snapshot tree.
The output path is outside the project source and must be a regular,
non-symlink PDF. Temporary data is removed after the job is destroyed.

The launcher closes inherited descriptors, isolates stdin, sets parent-death
SIGKILL, resource limits and `no_new_privs`, then installs an architecture-checked
seccomp allowlist for ARMv7, ARM64 and x86_64 host tests. Network/socket,
subprocess creation and ptrace syscalls are
not allowed; failure to install isolation fails compilation. Internet permission
belongs to the service downloader only; the compiler's seccomp rules are not
relaxed. `IdentifyByBusName` validates the client executable
(`ru.abedul.abedul`) and requires its signing key to match the plugin's key.
Both packages must therefore be signed using the same application key.

Filesystem confinement combines Typst's project-root restrictions with the
Aurora application sandbox, as with TinyTeX's production launcher. This is
**not** a separate mount namespace or Landlock sandbox and cannot claim to
contain arbitrary native-code exploitation of the compiler. Treat untrusted
documents/fonts/Wasm as compiler inputs, not as safe native programs. A
supported kernel must provide seccomp filter and no_new_privs.

## Host-only verification

Host tests need CMake, C++11, zlib and Qt5 Core/DBus/Network/Test:

```sh
cmake -S . -B /tmp/abedul-typst-tests -DABEDUL_HOST_TESTS=ON
cmake --build /tmp/abedul-typst-tests
(cd /tmp/abedul-typst-tests && dbus-run-session -- ctest --output-on-failure)
python3 tests/test_runtime.py /tmp/abedul-typst-tests/ru.abedul.typst-launcher /path/to/official/typst
```

Use the matching pinned x86_64 musl binary for host runtime tests.
Set `TYPST_TEST_RUNTIME` to its extracted directory to exercise the actual
compiler through Qt's CompileJob and the Probe version check. With the Aurora
Silica modules installed, `-DABEDUL_GUI_TESTS=ON` additionally tests the
information page in portrait and landscape using Qt's minimal platform.
The production ARMv7/ARM64 binary, Aurora GUI, signing and installation require
separate authorized device validation. Host-test builds never download either
device runtime or build an Aurora application/RPM.

For real transitive/offline verification, set `TYPST_TEST_PACKAGES` to a directory
containing official `cetz-0.3.4.tar.gz` and `oxifmt-0.2.1.tar.gz`. The same test
uses live HTTPS instead when `TYPST_LIVE_PACKAGES=1`; its second compilation
always uses a network-failing transport to verify zero requests on cache hits.
