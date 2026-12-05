<p align="center">
  <img src=".github/branding/readme-banner.png" alt="Outrunner Banner" width="100%">
</p>

# Outrunner

> **Project status:** Experimental, pre-`v0.1` · **Language standard:** C++23, C23 · **License:** Apache-2.0

Outrunner is an open-source, vendor-neutral GPU compute stack: a small kernel language, a compiler and a runtime that aim to let you write a parallel kernel once and run it fast on CPUs and on GPUs from different vendors. It is inspired by the CUDA programming model, keeps the concepts that make that model approachable, and improves its ergonomics where a clearly better design exists.

Near-native performance is a **goal**, not a claim. No vendor-comparison benchmark results are published yet; when they are, they will be published with raw data, scripts and every run, including the losses (`docs/BENCHMARKING.md` in the future).

The project, being an experimental endeavour to begin with and currently in its pre-v0.1 phase, can occassionally be subjected
to architecture rewrites and redesign. Previous work would temporarily be stored in `_legacy/` for backup and safekeeping until a plan is set and the architecture is agreed upon for the most part, and with the Outrunner MVP is launched.

## Goals

- **Write once, run on many devices:** one kernel for CPUs and for NVIDIA, AMD and Intel GPUs.
- **Familiar concepts:** grids, blocks, threads, shared memory, barriers, streams and events, so GPU programmers feel at home.
- **Better developer experience:** typed memory handles, clearer errors, deterministic floating-point rules across devices, automatic per-device tuning, and diagnostics that explain what the runtime decided and why.
- **Correctness first:** independent reference implementations and an IR interpreter check every backend.
- **Fully open source,** with a clean-room development process (`docs/CLEAN_ROOM.md`).

## Non-goals

- Not a driver replacement.
- Not binary- or source-compatible with CUDA, and not affiliated with or endorsed by NVIDIA. CUDA and other product names are trademarks of their owners and are used descriptively only.
- Multi-vendor portability is a design goal and is **not claimed for any device until tested on it**.

## Contributing

Outside contributions are not being accepted yet. A contribution policy and contributor agreement will be published before that changes.

## License

(C) Copyright 2026 | Apache-2.0. See `LICENSE`.
