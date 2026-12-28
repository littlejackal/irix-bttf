# Where these sources are from

| Folder | What | From | SHA-256 of the archive | Left out |
|---|---|---|---|---|
| `tightvnc/` | TightVNC 1.3.10 for Unix. GPL, version 2 or later: `LICENCE.TXT` | https://www.tightvnc.com/download/1.3.10/tightvnc-1.3.10_unixsrc.tar.bz2 | `f48c70fea08d03744ae18df6b1499976362f16934eda3275cead87baad585c0d` | `Xvnc/`, `classes/` |
| `jpeg-6b/` | libjpeg 6b, by the Independent JPEG Group. Licence: `README` | https://www.ijg.org/files/jpegsrc.v6b.tar.gz | `75c3ec241e9996504fe02a9ed4d12f16b74ade713972f3db9e65ce95cd27e35d` | nothing |
| `zlib-1.2.13/` | zlib 1.2.13. Licence: `LICENSE` | https://github.com/madler/zlib/releases/download/v1.2.13/zlib-1.2.13.tar.gz | `b3a24de97a8fdbc835b9833169501030b8977031bcb54b3b3ac13740f846ab30` | all its folders |
| `mips-pseudo-simd/` | mips-pseudo-simd 0.1. MIT licence: the first lines of `pseudo_simd.h` | https://github.com/kulichbulich/mips-pseudo-simd/releases/download/v0.1/mips-pseudo-simd-0.1.tar.gz | `6056ba5960f505a402dd6ec65cf42148fa946d8b2d84caa4c341b046fc0b1ab5` | everything but the files in its `src/` |

`jpeg-6b/`, `zlib-1.2.13/` and `mips-pseudo-simd/` are unchanged. The build changes a few settings in a copy of
libjpeg, and adds our `jdswar.c` to it, with `pseudo_simd.h` and `version.h` from `mips-pseudo-simd/`. The other files
there aren't compiled.

`tightvnc/` holds our changes. Every file that we changed says so in its first line. `vncviewer/embedded.c` and
`vncviewer/bench.h` are ours. To see all changes, unpack the original and compare:

    diff -ru vnc_unixsrc client/viewer/tightvnc

When you change another file of theirs, add the same first line to it.
