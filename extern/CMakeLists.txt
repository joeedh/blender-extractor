# Vendored third-party code. litestl is added from the top-level CMakeLists.txt.

# zstd: the decompressor only (BSD license, see zstd/LICENSE).
add_library(bx_zstd STATIC
  zstd/lib/common/debug.c
  zstd/lib/common/entropy_common.c
  zstd/lib/common/error_private.c
  zstd/lib/common/fse_decompress.c
  zstd/lib/common/xxhash.c
  zstd/lib/common/zstd_common.c
  zstd/lib/decompress/huf_decompress.c
  zstd/lib/decompress/zstd_ddict.c
  zstd/lib/decompress/zstd_decompress.c
  zstd/lib/decompress/zstd_decompress_block.c
)
target_include_directories(bx_zstd SYSTEM PUBLIC zstd/lib)
# No assembly (huf_decompress_amd64.S is not vendored), no legacy formats, no tracing.
target_compile_definitions(bx_zstd PRIVATE
  ZSTD_DISABLE_ASM=1 ZSTD_LEGACY_SUPPORT=0 ZSTD_TRACE=0 XXH_NAMESPACE=ZSTD_)

# miniz: tinfl (raw deflate inflate) only (MIT license, see miniz/LICENSE).
add_library(bx_miniz STATIC miniz/miniz_tinfl.c)
target_include_directories(bx_miniz SYSTEM PUBLIC miniz)
target_compile_definitions(bx_miniz PUBLIC
  MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ARCHIVE_APIS MINIZ_NO_ZLIB_APIS)
