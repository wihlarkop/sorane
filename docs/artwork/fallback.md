# Deterministic missing-art fallback

`src/artwork/fallback.c` paints an original abstract Quiet Signal motif. It has
no LVGL dependency and does not read metadata or artwork files. A caller passes
a stable ID (album ID preferred; track ID is suitable when no album ID exists),
dimensions, stride, and a caller-owned pixel buffer. Identical IDs and geometry
produce identical pixels across runs and platforms.

## Pixel and ownership contract

- Packed RGB888 bytes in R, G, B order; this is independent of host endianness.
- Stride is bytes between row starts and must be at least `width * 3`.
- Capacity must cover `(height - 1) * stride + width * 3`; row padding is not
  written.
- Caller allocates, owns and frees/reuses the buffer. The renderer allocates
  nothing and returns an explicit error without writing if validation fails.
- Width and height must each be in `1..360`. This covers compact thumbnails
  (for example 32x32) through the 360x360 host display.
- A null ID or zero-length ID uses `sorane:missing-art`. ID bytes are hashed
  with 32-bit FNV-1a, followed by the original length and a truncation marker.
  At most 256 ID bytes are read, so long identifiers cannot cause unbounded
  work. Pass an explicit byte length; no NUL scan is performed.

## Memory and performance limits

Peak renderer-owned dynamic memory is **0 bytes**. The largest tightly packed
output (360x360 RGB888) requires **388,800 bytes** (380 KiB); a 32x32 image
requires 3,072 bytes. Include any caller-selected row padding in the allocation.
Worst-case work is bounded by 129,600 pixels and three short integer-distance
stroke checks per pixel. No timing target is claimed; integrators should
measure on the eventual target before selecting repeated redraw behavior. Reuse
the output buffer and render only when the stable ID or requested dimensions
change. Very small images remain valid but may not resolve every geometric
detail. The component does not provide text, album title rendering, alpha,
scaling, caching, or LVGL object management.

## Standalone fixtures

Configure and run with the local Windows VS2022 toolchain:

```powershell
cmake -S tools/artwork -B build-artwork-fixture
cmake --build build-artwork-fixture --config Debug
ctest --test-dir build-artwork-fixture -C Debug --output-on-failure
```

Add `-DSORANE_ARTWORK_SANITIZERS=ON` at configure time to enable AddressSanitizer
on MSVC, or AddressSanitizer and UndefinedBehaviorSanitizer on GCC/Clang. The
fixture pins FNV
digests for 32x32 and 360x360 output, checks repeatability, empty/missing and
long IDs, dimensions/stride/capacity errors, row padding, and sentinel guards.
