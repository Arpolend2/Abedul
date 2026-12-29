# Abedul

An independent native Overleaf client for Aurora OS.

<p>
  <img src="docs/images/abedul-editor-pdf.png" width="32%" alt="LaTeX editor and PDF preview on one screen">
  <img src="docs/images/abedul-history.png" width="32%" alt="Project change history">
  <img src="docs/images/abedul-cover.png" width="32%" alt="Desktop cover with code, PDF thumbnail and quick actions">
</p>

- Sign in to Overleaf Cloud or a self-hosted server, create projects, browse their folders, and upload multiple files, rename or delete files.
- Save and compile LaTeX with a PDF preview and two-way SyncTeX navigation.
- Choose the editor layout in Settings: Focused (shows the editor and PDF on separate pages) and Two-pane (shows them side by side in landscape, with an option to place the PDF on the right or left).
- Use Ctrl+S to save and compile, Ctrl+Y to redo an editor change, or Ctrl++ / Ctrl+- and Ctrl+mouse wheel to zoom the editor or PDF.
- Open Reverso from the editor toolbar to translate text and view usage examples. Choose the languages in the popup. Ctrl+R translates selected plain text, or the word at the cursor when nothing is selected, in the reverse direction and shows the result near the cursor.
- Press Ctrl+W while the cursor is inside LaTeX math (`$...$`, `\(...\)`, `\[...\]`, `$$...$$`, or a supported equation environment) to query it via WolframAlpha. Labels and comments are removed from equation environments. Results appear in a compact popup beside the cursor. The calculator icon in the editor toolbar also opens a field for entering a formula separately.
- Local LaTeX hints appear as you type commands; press Tab to accept them. On their own line, `\eqn`, `\equ`, `\tab`, `\fig`, `\lstlisting` and `\lstpython` expand into blocks; the last inserts a Python-configured listing.
- Python files offer local keyword, builtin and document-identifier completions. Tab accepts the hint; on their own line, `def`, `class`, `for` and `ifmain` expand into snippets.
- Invite collaborators, manage their access and pending invitations, and view project history, comments and chat where the server supports them. Sharing management requires project administrator access. Pull down to refresh the project list, project files, main-document list and collaboration pages.
- The Sci-Hub toolbar button opens a DOI or article URL in the external browser. Its full HTTPS base address can be changed in Settings.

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
