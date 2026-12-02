# Third-party code

| Directory | What | Version | License |
|---|---|---|---|
| `litestl/` | git submodule, `https://github.com/joeedh/litestl` | see `git submodule status` | MIT |
| `zstd/` | decompressor subset of Zstandard (`lib/common`, `lib/decompress`, `zstd.h`, `zstd_errors.h`) | v1.5.7 (`f8745da6ff1ad1e7bab384bd1f9d742439278e99`) | BSD (`zstd/LICENSE`); zstd is dual BSD/GPLv2 and is used here under BSD |
| `miniz/` | inflate only (`miniz_tinfl.c` + the headers `miniz.h` includes) | 3.0.2 (`293d4db1b7d0ffee9756d035b9ac6f7431ef8492`) | MIT (`miniz/LICENSE`) |

Local changes:

- `miniz/miniz_export.h` is ours. miniz normally generates it from CMake.
- Nothing else is modified. Only the files listed above were copied from the upstream
  trees: no compressor, dictionary builder, legacy formats, threading, or the amd64
  assembly decoder (`ZSTD_DISABLE_ASM` is set).

To upgrade, copy the same file set from the new release and update this table.
