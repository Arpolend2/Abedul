SyncTeX 1.21 parser by Jerome Laurens.

Imported from TeX Live at commit
002dcd3eac30db5c352f53d4181737961cc7ee9a:
https://github.com/TeX-Live/texlive-source/tree/002dcd3eac30db5c352f53d4181737961cc7ee9a/texk/web2c/synctexdir

This revision includes the upstream fix for CVE-2026-63729.
Local change: synctex_scanner_input_with_tag stops at a null input node.
All other parser sources and headers are unmodified.

Original copyright and license notices are preserved in each file.
The license is also installed from licenses/SyncTeX-X11.txt.
The parser uses zlib, already required by Abedul.

Abedul only gives the scanner a private temporary output name. Input names
are resolved lexically against the compilation's snapshotSource and must
match a key in the exact submitted snapshot; the scanner never opens them.
