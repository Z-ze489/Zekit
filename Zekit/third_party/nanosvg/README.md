# Vendored nanosvg

- Upstream: https://github.com/memononen/nanosvg
- Commit: `239e102ec2c691f2902e20ace2ed36ee4a35cfe6` (master, 2026-12-20)
- Files: `nanosvg.h`, `nanosvgrast.h`, `LICENSE.txt` (copied from `src/`)
- License: zlib
- Modifications: one hardening patch in `nanosvg.h` (`nsvg__parseStyle`):
  the right-trim loop now inspects `end[-1]` and skips empty declarations,
  fixing a one-byte heap-buffer-overflow read when a `style` value or CSS
  class block ends with a semicolon or whitespace. The implementation macros
  (`NANOSVG_IMPLEMENTATION` and `NANOSVGRAST_IMPLEMENTATION`) are defined in
  exactly one translation unit, `Zekit/image/ZeSvgCodec.cpp`, which also does
  all input validation before calling upstream.

Used by the built-in image decoder to rasterize SVG files.
