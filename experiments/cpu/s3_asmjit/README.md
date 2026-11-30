# Spike S3 — AsmJit Prototype & CPU Backend Feasibility

**Status:** In progress (desktop x86-64 execution and AArch64 cross-emission complete; Fedora laptop fallback and `qemu-aarch64` execution pending)  
**Date:** 2026-11-30  
**Related:** `D-021`, `D-034`, `docs/ROADMAP.md` (Spike S3)

## Purpose

Verify whether AsmJit's low-level assemblers (`asmjit::x86::Assembler` and `asmjit::a64::Assembler`) can carry Outrunner's CPU JIT backend across x86-64 (with runtime AVX2 dispatch) and AArch64 (`D-021`), and document the register-allocation approach before starting `OR-M2`.

## Dependency Pinning

- **Library:** AsmJit (`v1.25.0` header macro `ASMJIT_LIBRARY_VERSION`)
- **Repository:** `https://github.com/asmjit/asmjit.git`
- **Pinned Commit:** `c5e044a02494a0f01c2399940b7cd50e59880d67` (pinned 2026-11-30; upstream does not publish Git tags)
- **License:** Zlib (recorded in `THIRD_PARTY_LICENSES` per `docs/CLEAN_ROOM.md` section 6)

## Build & Run

### Windows x86-64 (MSVC)

```powershell
cmake -S experiments/cpu/s3_asmjit -B build-s3
cmake --build build-s3 --config Release
.\build-s3\Release\s3_asmjit.exe
```

### Linux x86-64 (Fedora)

```bash
cmake -S experiments/cpu/s3_asmjit -B build-s3 -DCMAKE_BUILD_TYPE=Release
cmake --build build-s3
./build-s3/s3_asmjit
```

### AArch64 Cross-Build & QEMU User-Mode Verification (Fedora)

```bash
cmake -S experiments/cpu/s3_asmjit -B build-s3-aarch64 \
  -DCMAKE_SYSTEM_NAME=Linux \
  -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++ \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-s3-aarch64
qemu-aarch64 ./build-s3-aarch64/s3_asmjit
```

## Observed Results

### Windows Desktop (AMD Ryzen 5 7600X, MSVC Release)

- Host Detection: `x86-64`, `Windows`, `MSVC`, 12 hardware threads; reports `SSE2`, `SSE4.2`, `AVX`, `AVX2`, `FMA`, `AVX-512F`, `AVX-512BW`, `AVX-512VL`.
- Stage 1 (JIT Smoke Test): `fn()` returning `42` executed and returned `42`.
- Stage 2 (ABI Argument Passing): `add_i32` reading MSVC x64 registers (`ecx`, `edx`) passed `(17, 25) -> 42, (-10, 4) -> -6, (0, 0) -> 0`.
- Stage 3 (Scalar FP32 `vector_add`): `movss`/`addss`/`movss` loop with scaled-index addressing `[base + rax*4]` and zero-length guard passed `n = 0, 1, 7, 1024`.
- Stage 4 (AVX2 FP32 `vector_add`): 8-wide `vmovups`/`vaddps`/`vmovups` loop + scalar tail loop + `vzeroupper` passed `n = 0, 1, 7, 8, 9, 15, 16, 1029` and an unaligned `+1` float sub-slice (`n = 17`).
- Stage 5 (AArch64 Cross-Assembly): `asmjit::a64::Assembler` targeting `Arch::kAArch64` emitted 11 valid 32-bit ARMv8-A instruction words (`0xd2800009` through `0xd65f03c0`).

### Fedora Laptop & QEMU User-Mode

- Linux x86-64 Run: `[Pending Fedora laptop run]`
- QEMU AArch64 Run: `[Pending qemu-aarch64 run]`

## Proposed Register-Allocation Approach (`D-021`)

Outrunner's CPU JIT backend will use `asmjit::x86::Assembler` and `asmjit::a64::Assembler` directly rather than `asmjit::x86::Compiler`, keeping instruction selection and register allocation under Outrunner's own control.

1. **Architecture-Specific Calling-Convention Prologue/Epilogue:** Kernel entry arguments are bound explicitly from host ABI registers (`rcx, rdx, r8, r9` on Win64; `rdi, rsi, rdx, rcx` on System V AMD64; `x0..x7` on AAPCS64). Any callee-saved GPRs or vector registers touched by a lowered kernel are pushed/restored in a deterministic prologue/epilogue. On Windows x64 (MSVC), xmm6–xmm15 are callee-saved and must be saved/restored in the prologue/epilogue if allocated, whereas on System V AMD64 (Linux/macOS) all ymm0–ymm15 registers are volatile.
2. **Linear-Scan Allocator over SSA / Liveness Intervals:** Because Outrunner kernels lower from structured loop/elementwise IR blocks with explicit live ranges, a single-pass linear-scan allocator over physical register pools (`ymm0..ymm15` on AVX2, `v0..v31` on AArch64 NEON, plus volatile GPR scratch pools) maps virtual values to physical registers.
3. **Spill-Slot Framing & SIMD Tail Lowering:** Values exceeding physical register pressure spill to 32-byte aligned stack slots off `rsp`/`sp`. Vectorized loops lower main blocks at native vector width (8x FP32 for AVX2, 4x FP32 for NEON) and emit scalar tail loops for remaining `n % width` elements, followed by `vzeroupper` on x86-64.
