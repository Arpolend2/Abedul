# Abedul Python

An offline Python execution plugin for Abedul. It bundles CPython 3.11, NumPy,
Matplotlib and their dependencies. ARM64 uses pinned packages from PyIDE;
ARMv7 builds its scientific modules from pinned sources with the Aurora SDK.
Matplotlib uses the non-interactive Agg backend. Open figures are captured as PNGs
when `plt.show()` is called and again at the end of execution; Abedul displays them
after stdout and stderr. A run returns at most 8 plots and 8 MiB total, with a
2 MiB limit per plot.
The plugin does not include pip, ensurepip, an interactive terminal or package
installation. The signed RPM must be checked separately against the 50,000,000-byte
limit before release.

The standalone information page uses the same scrollable layout as the other
Abedul plugins and supports portrait and landscape orientations.

The ARMv7 source build requires an x86-64 Linux SDK host with `qemu-arm` (or
`qemu-arm-static`), Ninja, CMake, pkg-config and host build tools. It downloads
and verifies the sources listed in `tools/armv7_sources.json`. If that build
fails, CMake prints the two build directories that must be removed before retrying.

In a `.tex` document use standalone `python`, `minted` (language `python`) or
`lstlisting` (option `language=Python`) block delimiters. In a `.typ` document use
a standalone fenced raw block beginning with three or more backticks followed by
`python` and ending with the same number of backticks. Place the cursor inside
the block and press Ctrl+P. The unsaved editor text is used. Output replaces the
PDF preview until the next compilation; the PDF and document are not modified.

Only the selected block is executed. A request is limited to 256 KiB UTF-8;
stdout and stderr are individually limited to 64 KiB including a truncation
marker. Execution is stopped after 15 seconds or on excess output. Child
processes and network sockets are disabled. Python runs under the Aurora
application sandbox and can still access resources allowed to this plugin;
do not execute untrusted code.
