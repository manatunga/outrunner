# Spike S3 — AsmJit Prototype & CPU Backend Feasibility

**Status:** Complete (2026-11-30). x86-64 verified natively on Windows (MSVC) and Fedora (GCC); AArch64 verified live under QEMU user-mode emulation in a `linux/arm64` container.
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

### AArch64 Live Execution via `linux/arm64` Container (Fedora + QEMU `binfmt_misc`)

Direct host cross-compilation with `aarch64-linux-gnu-g++` is blocked on Fedora 45: installing `sysroot-aarch64-fc45-glibc` provides C runtime objects (`crt1.o`, `libc`), but Fedora does not package a matching AArch64 `libstdc++` sysroot, causing CMake's C++ link check to fail with `cannot find -lstdc++`. Running inside a `linux/arm64` container with `qemu-aarch64` registered in `/proc/sys/fs/binfmt_misc` (`systemd-binfmt`) provides a complete native-to-target `g++` and `libstdc++` toolchain:

```bash
podman run --platform linux/arm64 \
  -v /home/manatunga/Projects/outrunner:/workspace:Z \
  -w /workspace \
  quay.io/fedora/fedora:latest \
  bash -lc "dnf install -y cmake gcc-c++ make git && \
    cmake -S experiments/cpu/s3_asmjit -B build-s3-aarch64 -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build-s3-aarch64 && \
    ./build-s3-aarch64/s3_asmjit"
```

## Observed Results

### Windows Desktop (AMD Ryzen 5 7600X, MSVC Release)

- Host Detection: `x86-64`, `Windows`, `MSVC`, 12 hardware threads; reports `SSE2`, `SSE4.2`, `AVX`, `AVX2`, `FMA`, `AVX-512F`, `AVX-512BW`, `AVX-512VL`.
- Stage 1 (JIT Smoke Test): `fn()` returning `42` executed and returned `42`.
- Stage 2 (ABI Argument Passing): `add_i32` reading MSVC x64 registers (`ecx`, `edx`) passed `(17, 25) -> 42, (-10, 4) -> -6, (0, 0) -> 0`.
- Stage 3 (Scalar FP32 `vector_add`): `movss`/`addss`/`movss` loop with scaled-index addressing `[base + rax*4]` and zero-length guard passed `n = 0, 1, 7, 1024`.
- Stage 4 (AVX2 FP32 `vector_add`): 8-wide `vmovups`/`vaddps`/`vmovups` loop + scalar tail loop + `vzeroupper` passed `n = 0, 1, 7, 8, 9, 15, 16, 1029` and an unaligned `+1` float sub-slice (`n = 17`).
- Stage 5 (AArch64 Cross-Assembly): `asmjit::a64::Assembler` targeting `Arch::kAArch64` emitted 11 valid 32-bit ARMv8-A instruction words (`0xd2800009` through `0xd65f03c0`).

### Fedora Laptop, native x86-64 (Intel Core Ultra 7 155H, GCC)

- Host: x86-64, Linux, GNU ABI, 22 hardware threads; reports `SSE2`, `SSE4.2`, `AVX`, `AVX2` and `FMA` (`yes`) and `AVX-512F`, `AVX-512W`, `AVX-512VL` (`no`). AsmJit `1.25.0`.
- Stages 1–4: Passed natively on Linux/GNU ABI, including System V argument registers (`edi`, `esi`) in Stage 2 and AVX2 + VEX scalar tail + canary verification in Stage 4.
- Stage 5 (AArch64 Cross-Assembly): Emitted the same 11 AArch64 instruction words as on Windows (`0xd2800009` through `0xd65f03c0`).

### AArch64, live execution under QEMU user-mode (`linux/arm64` container)

- Environment: `AArch64`, `Linux`, `GNU` ABI, 64-bit.
- Stage 5: `AArch64 live execution (0, 1, 7, 1024) : PASS`. JIT-allocated executable memory worked under emulation.
- `CpuInfo` under Emulation: `Detected: yes`, but `Vendor` and `Brand` are empty, `Family/Model` reads `0/0`, and `HW threads` (`22`) reflects the host. Runtime CPU-feature dispatch on AArch64 cannot be validated in emulation and requires native hardware (`B-008`).

## Proposed Register-Allocation Approach (`D-021`, not tested in S3)

Spike S3 used fixed, hand-assigned registers. For `OR-M2`, Outrunner's CPU JIT backend will use `asmjit::x86::Assembler` and `asmjit::a64::Assembler` directly rather than `asmjit::x86::Compiler`, keeping instruction selection and register allocation under Outrunner's own control:

1. **Architecture-Specific Calling-Convention Prologue/Epilogue:** Kernel entry arguments are bound explicitly from host ABI registers (`rcx, rdx, r8, r9` on Win64; `rdi, rsi, rdx, rcx` on System V AMD64; `x0..x7` on AAPCS64). Any callee-saved GPRs or vector registers touched by a lowered kernel are pushed/restored in a deterministic prologue/epilogue: on Windows x64, the low 128 bits of `xmm6`–`xmm15` are callee-saved; on System V AMD64, all `ymm0`–`ymm15` registers are volatile; on AAPCS64, the low 64 bits of `v8`–`v15` (`d8`–`d15`) are callee-saved while `v0`–`v7` and `v16`–`v31` are volatile.
2. **Linear-Scan Allocator over SSA / Liveness Intervals:** Because Outrunner kernels lower from structured loop/elementwise IR blocks with explicit live ranges, a single-pass linear-scan allocator over physical register pools (`ymm0..ymm15` on AVX2, `v0..v31` on AArch64 NEON, plus volatile GPR scratch pools) maps virtual values to physical registers.
3. **Spill-Slot Framing & SIMD Tail Lowering:** Values exceeding physical register pressure spill to 32-byte aligned stack slots off `rsp`/`sp`. Vectorized loops lower main blocks at native vector width (8x FP32 for AVX2, 4x FP32 for NEON) and emit scalar tail loops for remaining `n % width` elements, followed by `vzeroupper` on x86-64.

## Conclusion and limitations

AsmJit's `x86::Assembler` and `a64::Assembler` are sufficient to emit, load, and execute FP32 `vector_add` kernels on x86-64 (scalar and AVX2 with a VEX-clean tail loop) and AArch64 (scalar), confirming `D-021`'s library choice (`D-043`). Not shown in S3: a NEON vector loop, AArch64 CPU-feature detection and throughput profiling on real hardware (`B-008`), and the linear-scan register allocator itself, which is only proposed here.
