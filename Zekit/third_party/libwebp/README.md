# Vendored libwebp (decode-only subset)

- Upstream: https://github.com/webmproject/libwebp
- Version: 1.4.0 (tag `v1.4.0`)
- License: BSD 3-Clause (`LICENSE`), plus the WebM patent grant (`PATENTS`)
- Files: decoder subset only:
  - `src/dec/` (10 C files + headers)
  - `src/dsp/` (decoder and shared DSP files; encoder-only `enc*.c`,
    `cost*.c`, `lossless_enc*.c`, `ssim*.c` are omitted)
  - `src/utils/` (common utilities and decoder-only utilities; encoder-only
    `bit_writer_utils.c`, `huffman_encode_utils.c`, `quant_levels_utils.c`
    are omitted)
  - `src/webp/` public headers needed by the decoder (plus `encode.h` only
    because upstream `src/utils/utils.c` / `palette.c` include it)
- Omitted: `src/enc/`, `src/mux/`, `src/demux/`, `sharpyuv/`, examples,
  tests, build scripts and all encoder entry points. The RIFF/ANMF container
  is parsed and validated by Zekit's wrapper (`Zekit/image/ZeWebpCodec.cpp`),
  which also counts animation frames, so demux is not needed.
- Modifications: `src/dsp/lossless.h` had its encoder-only declarations and
  the `src/enc/histogram_enc.h` include removed (the encoder is not vendored).
  No other functional changes.

Used by the built-in image decoder (`Kit::DecodeWebp`, `ImageFormat::Webp`)
for lossy, lossless and alpha WebP, including the first frame of animations.
The wrapper enforces source-size, dimension, pixel-budget and animation-frame
limits before libwebp decodes any pixels.
