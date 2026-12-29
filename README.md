# Abedul

An independent native Overleaf client for Aurora OS.

<p>
  <img src="docs/images/abedul-editor-pdf.png" width="32%" alt="LaTeX editor and PDF preview on one screen">
  <img src="docs/images/abedul-history.png" width="32%" alt="Project change history">
  <img src="docs/images/abedul-cover.png" width="32%" alt="Desktop cover with code, PDF thumbnail and quick actions">
</p>

- sign in to overleaf.com or custom server, create projects, manage files, share and review changes;
- two-way SyncTeX navigation;
- two editor layouts: Focused (editor and PDF on separate pages) and Two-pane (side by side in landscape, with PDF on the right or left);
- use all the common keyboard shortcuts like Ctrl+S to save and compile, Ctrl+Z / Ctrl+Y to undo and redo, or Ctrl++ / Ctrl+- and Ctrl+mouse wheel to zoom;
- Reverso in the editor toolbar for text translation and usage examples, use the AppBar button or press Ctrl+R in the editor;
- WolframAlpha queries directly inside LaTeX math, press Ctrl+W while the cursor is inside`$...$`, `\(...\)`, `\[...\]`, `$$...$$`, etc;
- local LaTeX hints as you type commands, press Tab to accept them;
- on their own line, `\eqn`, `\equ`, `\tab`, `\fig`, `\lstlisting` and `\lstpython` expand into blocks;
- Sci-Hub toolbar button because science must be free🏴‍☠️

## Build

Run `git submodule update --init --recursive` and build `CMakeLists.txt` with Aurora SDK 5.2.1. PDFium and libjpeg-turbo are downloaded during the build; source archives must include `vendor/PdfViewer`.

The optional [TinyTeX](plugins/TinyTeX/README.md), [Typst](plugins/Typst/README.md), and [Python](plugins/Python/README.md) plugins are separate applications, each with its own build instructions.
The settings downloader uses each plugin's most recently published stable GitHub
release, independently of the Abedul release. Plugin release tags must use
`<plugin>-v<version>-<release>` (for example `typst-v2.1.3-10`) and contain
exactly one `ru.abedul.<plugin>-<version>-<release>.<architecture>.rpm` for
each supported architecture (`aarch64` and `armv7hl`). Publish plugin releases
without marking them as the repository's latest application release. Downloads
are checked against GitHub's published size and SHA-256 metadata.

## License

Abedul and its first-party TinyTeX, Typst and Python plugins are licensed under the [GNU General Public License, version 3](LICENSE). Third-party code and bundled runtimes remain under their respective licenses, including the BSD-3-Clause-licensed `qml/pages/SyncPdfView.qml` and PDF Viewer; see each plugin's license notices.

## Third-party code

[PDF Viewer](https://gitlab.com/omprussia/examples/PdfViewer) (AmberPDF and adapted QML), [PDFium binaries](https://github.com/bblanchon/pdfium-binaries), [libjpeg-turbo](https://github.com/libjpeg-turbo/libjpeg-turbo), [SyncTeX](https://github.com/TeX-Live/texlive-source/tree/002dcd3eac30db5c352f53d4181737961cc7ee9a/texk/web2c/synctexdir) by Jerome Laurens (X11; see `licenses/SyncTeX-X11.txt` and `vendor/synctex/README.txt`), and the [RheniumBeta](https://gitlab.com/Danyok/rheniumbeta) icon (BSD-3-Clause; see `licenses/RheniumBeta-BSD-3-Clause.txt`). This software is based in part on the work of the Independent JPEG Group.
