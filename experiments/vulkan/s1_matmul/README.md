# S1: Vulkan matmul ceiling (RTX 5070)

**Status:** complete, 2026-11-29. Spike for the v0.1 matmul target (see D-042 in `docs/DESIGN_DECISIONS.md`).

## Question

How fast can a hand-written, single-file Vulkan compute FP32 matmul get on the RTX 5070 with no vendor library and no tuning framework, and what does that say about a realistic v0.1 target?

## Environment

- GPU: NVIDIA GeForce RTX 5070, driver 610.88, Windows (WDDM). The GPU also drives the display; about 6.7 of 12 GiB VRAM was in use by desktop apps.
- Vulkan: instance 1.4.363 (SDK), device API 1.4.341. Validation layer enabled, zero warnings.
- Build: MSVC 19.44 Release, /W4; shaders compiled with glslc (shaderc v2026.4).
- CPU reference: double precision, tolerance 1e-4.

## Method

- Row-major FP32 square matmul, C = A \* B, sizes N = 256, 512, 1000, 1024, 2048, 4096.
- A, B, C live in DEVICE_LOCAL storage buffers. A single HOST_VISIBLE | HOST_COHERENT staging buffer moves data in and out with vkCmdCopyBuffer.
- Timing: GPU timestamp queries around the compute dispatch only (copies excluded). 3 warmup runs, then 10 timed runs; the table reports the median.
- Throughput: 2 \* N^3 / time.
- Dedicated compute-only queue family (family 2, 64 timestamp bits).

## Variants

| Variant     | Shader                   | Notes                                                                                                  |
| ----------- | ------------------------ | ------------------------------------------------------------------------------------------------------ |
| Naive       | `matmul_naive.comp`      | 16x16 workgroup, one output element per thread                                                         |
| Tiled       | `matmul_tiled.comp`      | 16x16 workgroup, 16x16 shared-memory tiles                                                             |
| Reg-blocked | `matmul_regblocked.comp` | 16x16 workgroup (256 threads), 4x4 register tile per thread, 64x64 output tile, padded `tileA[16][17]` |

## Results (median GFLOP/s, `results_desktop.csv`)

maxAbsError was 0 on all 18 runs.

|    N |    Naive |    Tiled | Reg-blocked | Reg-blocked time (ms) | Reg-blocked, % of FP32 peak |
| ---: | -------: | -------: | ----------: | --------------------: | --------------------------: |
|  256 |   609.40 |   755.58 |    1,974.72 |                0.0170 |                        6.4% |
|  512 | 1,829.27 | 2,598.61 |    6,689.48 |                0.0401 |                       21.7% |
| 1000 | 2,716.01 | 4,298.97 |   10,240.90 |                0.1953 |                       33.2% |
| 1024 | 2,812.69 | 4,363.24 |   10,852.00 |                0.1979 |                       35.2% |
| 2048 | 2,879.02 | 4,724.51 |   12,579.90 |                1.3657 |                       40.8% |
| 4096 | 2,845.65 | 4,757.53 |   13,054.00 |               10.5285 |                       42.3% |

FP32 peak is about 30.87 TFLOP/s, computed from published boost-clock specifications. The GPU may not sustain boost clocks under this workload, and clocks were not recorded, so treat the percentages as lower bounds on efficiency.

## Findings

1. **Buffer placement dominated the first results.** With HOST_VISIBLE buffers (system memory over PCIe), N=1024 gave 175.8 / 289.2 / 210.1 GFLOP/s (naive / tiled / first reg-blocked). Moving the same naive and tiled kernels to DEVICE_LOCAL gave 2,812.7 and 4,363.2 GFLOP/s at N=1024 (about 16x and 15x). The first reg-blocked design looked slower than tiled only under that handicap.
2. **Reg-blocking pays once the memory path is right.** The refined kernel is about 2.5x faster than tiled at N=1024. The overall jump from the first tiled number (289.2) to the refined reg-blocked number (10,852.0) is about 37.5x, but it combines the memory-placement change and the kernel change, so it is not a clean measure of either.
3. **Small sizes are launch- and occupancy-bound.** At N=256 the 64x64 tiling produces 16 workgroups, far fewer than the GPU has compute units, and throughput is a fraction of the steady state.
4. **Steady state is flat from N=1000 up.** Throughput climbs slowly from 10.2 to 13.1 TFLOP/s between N=1000 and N=4096.
5. **Non-multiple sizes work.** N=1000 (not a multiple of the tile size) verified with maxAbsError 0 and cost little throughput versus N=1024.

## Gap analysis

The best kernel reaches 42.3% of theoretical FP32 peak at N=4096. A private comparison against a vendor FP32 library (TF32 disabled) was run in a separate repository, as required by `docs/CLEAN_ROOM.md` section 8. Its ratios are withheld here until the CUDA toolkit license terms on publishing comparisons have been checked.

Likely sources of the remaining headroom (hypotheses, not profiled):

- single-buffered K loop with a barrier every 16 K-steps, instead of double-buffered shared memory;
- scalar 32-bit global loads instead of 128-bit vector loads;
- one fixed 64x64 tile geometry, with no per-size or per-GPU tuning.

## Limitations

- One GPU, one driver, Windows only; the GPU was shared with the desktop compositor.
- Square, row-major FP32 only. No cooperative-matrix (tensor core) path.
- Clocks and power state were not recorded.
- No profiler data; causes above are hypotheses.

## Reproducing

Build with CMake (shaders are compiled by the CMake target) and run the S1 executable per size; it appends rows to `results_desktop.csv`. Columns: variant, N, median_ms, min_ms, GFLOPs, maxAbsError.

## Provenance (CLEAN_ROOM section 5)

Basis: original implementation. Sources consulted: Vulkan and SPIR-V specifications; general, publicly known GPU tiling and register-blocking techniques. Walkthroughs and boilerplate were drafted with AI assistants and reviewed by the maintainer (CLEAN_ROOM section 2). No NVIDIA material is in this directory.
