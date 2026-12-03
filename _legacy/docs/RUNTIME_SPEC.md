# Runtime Specification (Skeleton)

**Status:** Skeleton, updated 2026-12-01 (OR-M2.1). Records decided points and lists open ones. The runtime milestones (OR-M2 to OR-M5) fill it in.
**Related:** `DESIGN_DECISIONS.md` (D-022 to D-033, D-044), `ARCHITECTURE.md`, `LANGUAGE_SPEC.md`.

**Section status:** _Decided_, _Proposed_ (recommendation awaiting confirmation), _Open_.

## 1. Objects and ownership — Decided

- Objects: `Runtime`, `Device`, `Stream`, `Event`, `Buffer<T>`, `Module`, `Kernel`, specialization handles (D-031).
- Handles are move-only and release their resources when destroyed (D-029). A moved-from handle is valid-but-empty (`is_valid()` returns `false`); operations on an empty handle return `invalid_argument` (D-044).
- Children keep their parent state alive internally (`Buffer` and `Stream` retain `Device` state; `Device` retains `Runtime` state) so destruction order cannot dangle (D-044).
- A `Runtime` owns device enumeration, the tuning-cache location, logging configuration and the loaded Vulkan library. There is no hidden global context; `default_runtime()` is a convenience over an explicit object.
- **Open:** exact ownership relations between `Module`, `Kernel` and specialization handles (settled at OR-M4).

## 2. Devices and capabilities — Decided (CPU & model), Open (GPU fields)

- The CPU is a device in the same list as GPUs (D-022).
- Each device has a **capability descriptor** (`DeviceInfo`) separating what the driver _advertises_ from what Outrunner has _verified_ (D-033). A capability counts only after a correctness check and micro-benchmark, cached (D-022).
- **Decided base fields (D-044):** `BackendKind` (`Cpu`, `Vulkan`), device name, `shares_host_memory`, `max_block_dim` (`Dim3`), `max_threads_per_block`, `max_grid_dim` (`Dim3`), and `max_shared_memory_bytes` (`0` in OR-M2). All fields are treated as advertised until the verification harness arrives.
- **Open GPU fields:** vendor, driver and API versions, subgroup size range, push-constant size, `bufferDeviceAddress`, atomic capabilities (64-bit, float), memory-model support, cooperative-matrix support.
- Selection order: user choice, then default heuristic, then a fallback ladder (verified native fast path, Vulkan baseline, CPU).
- **Baseline requirement — Proposed:** a GPU qualifies for the Vulkan baseline only if it provides `bufferDeviceAddress`. The remaining minimum feature set is **Open** and depends on the pending `vulkaninfo` check (`ROADMAP.md`, v0.3).

## 3. Memory — Decided

- Memory kinds: device, host, managed; CPU memory is 64-byte aligned (D-023, D-024).
- Allocation goes through Outrunner's own sub-allocator behind an interface; users never see raw driver allocations.
- Device pointers are typed handles carrying device, kind and size, converting explicitly to raw addresses (`raw_address()`) when passed to kernels (D-044).
- Copies are skipped automatically on devices that share memory with the host; a query reports sharing.
- Staging for discrete GPUs is internal.
- **Zero-size allocations (D-044):** requesting `0` bytes returns a valid size-`0` `Buffer` handle.
- **Exhaustion behavior (D-044):** allocation never throws inside the core. On failure, the allocator reclaims pending deferred frees (flush and wait) and retries once before returning an out-of-memory `Result`.
- **Deferred frees (D-029, D-044):** each device tracks a counter of recorded work; freed blocks are tagged with the current counter and become reusable once completed work reaches the tag.
- **Open:** allocation alignment options beyond the 64-byte CPU default, managed-memory migration policy.

## 4. Streams and events — Decided

- A stream is an in-order queue; work in one stream runs in order; different streams may overlap (D-025).
- Each device has a simple default stream with no implicit synchronization with other streams.
- **Flush rule (D-044):** streams are deferred command lists; in OR-M2, work is recorded and submitted only on `synchronize()` or an explicit `flush()`. Destroying a `Stream` flushes and waits for its pending work.
- Dependent launches in one stream are separated by conservative full barriers; the barrier policy is pluggable (D-026).
- Events provide cross-stream ordering and timestamps (arrives in OR-M5).
- **Open:** size-based batching thresholds (deferred until measurements exist) and cross-device event-wait semantics.

## 5. Launch and dispatch — Decided

- A launch is a function call taking a kernel, grid (`Dim3`), block (`Dim3`), stream and arguments (D-027).
- **Validation order (D-044):** configurations are validated eagerly in order: (1) check all arguments including a 64-bit `grid * block` overflow check (`invalid_argument` on overflow), (2) `0` threads in any block dimension returns `invalid_argument`, (3) `0` blocks in any grid dimension is a valid no-op returning success and recording nothing.
- Block size, shared-memory size and tuning parameters are specialization parameters selecting cached pipeline variants, with explicit specialization handles, prewarming and shared-memory size classes.
- Oversized grids are split transparently; kernels marked as inter-block dependent return an error instead.
- Arguments are passed through small constants where they fit and through a runtime-packed buffer (opaque byte span across the backend boundary) otherwise.
- **Open:** exact argument-packing layout (settled in OR-M2.5), limits on argument size, behavior when specialization creation fails mid-stream.

## 6. Errors — Decided (model), Open (codes)

- Code-based C core and a `Result<T>` / `Result<void>` type mirroring `std::expected` (`[[nodiscard]]`); the C++ wrapper throws by default with a `Result` variant (D-028, D-044).
- Categories (`ErrorCode` enum): invalid argument, out of memory, unsupported feature, kernel compile error, device lost, verification failure.
- **Error representation & `noexcept` (D-044):** core functions are `noexcept`. An error carries an `ErrorCode` plus a static string-literal message (`const char*` / `std::string_view`)—never `std::string`, so OOM handling cannot allocate. `std::bad_alloc` and thread-creation failures are caught at the boundary and mapped to out-of-memory.
- Device-side errors surface at synchronization points.
- A lost device is marked invalid, its pending work fails, and it can be recreated.
- **Open:** numeric error code values and source-location error details (settled in OR-M3 and OR-M6).

## 7. Threading — Decided

Devices and the allocator are thread-safe. A stream shared between threads needs external synchronization (D-029).
**Open:** thread-safety of Module and Kernel creation, and of the tuning cache.

## 8. Tuning, caching and verification — Decided (design), Open (details)

- Autotuning searches tunable parameters per device; results go to a persistent cache keyed by kernel IR hash, device identity, driver version, parameters and compiler version (D-016, D-017).
- Every candidate and every newly trusted capability is checked against the oracles by the correctness harness (D-022, D-036).
- **Open:** cache file format, concurrency between processes, invalidation and eviction, and user-controlled tuning budgets.

## 9. Diagnostics — Decided

Event timestamps and a timing helper; a callback-based logger with levels; an "explain" trace; Chrome trace export; off by default with near-zero cost when disabled (D-033).
**Open:** the logger callback signature and the explain-trace record format.

## 10. C ABI conventions — Proposed

- Prefix `outrunner_`, snake_case (D-031); opaque handles; every function returns an error code and writes outputs through pointers.
- Size-prefixed structs: new fields are only appended, and the library reads the size to know the caller's version (D-032).
- API version negotiation at runtime creation; an experimental namespace for incubating features.
- No function in the stable surface throws or unwinds across the ABI boundary.
- Illustrative, not final:

```text
outrunner_result outrunner_runtime_create(const outrunner_runtime_desc* desc,
                                          outrunner_runtime* out_runtime);
```

## 11. C++ wrapper conventions — Proposed

Header-only; PascalCase types, snake_case functions, namespace `outrunner` (never `or`); typed `Buffer<T>`; exceptions by default, with a `Result`-returning variant (D-028, D-031). Illustrative, not final:

```text
auto dev = outrunner::Device::best();
auto stream = dev.default_stream();
auto a = dev.alloc<float>(n);
a.upload(host_a, stream);
stream.launch(add, grid_for(n, 256), 256, a, b, c, n);
stream.synchronize();
```

## 12. Backend interface (internal) — Decided (structure), Open (GPU extensions)

The runtime depends on backends through internal abstract C++ classes (`Backend`, `BackendDevice`, `BackendStream`) so no backend headers leak into `include/outrunner/` (D-044):

- `Backend`: device and capability discovery.
- `BackendDevice`: memory allocation/free (returning an opaque buffer token + size + `raw_address()`), host/device copies, kernel creation, and stream creation.
- `BackendStream`: recording launches (taking internal `LaunchParams` and an opaque byte span of arguments), recording barriers, recording copies, submitting, and waiting / reporting completed work counters.
  The CPU and Vulkan backends are the first two implementations. **Open:** timestamp queries and fault-reporting hooks added at OR-M4/OR-M5.

## 13. Versioning — Decided

Semantic versioning; no stability promises in 0.x; the C ABI is stable within a major version from v1.0.0 (D-032). The serialized IR is versioned: newer readers accept older IR; older readers reject newer IR with a clear error.

## 14. Open items summary

- `Module`, `Kernel` and specialization handle ownership details (OR-M4).
- GPU capability descriptor fields and the Vulkan baseline feature set (`vulkaninfo` check in v0.3).
- Alignment options beyond 64-byte CPU default and managed-memory migration policy.
- Size-based stream batching thresholds and cross-device event-wait semantics (OR-M5).
- Exact kernel argument-packing layout (OR-M2.5), argument size limits, and mid-stream specialization failure behavior.
- Numeric error code values (OR-M3) and compile-error source locations (OR-M6).
- Thread-safety of `Module` creation and the tuning cache.
- Cache file format, multi-process concurrency, invalidation, eviction, and tuning budgets (v0.2).
- Logger callback signature and explain-trace record format (v0.4).
- Backend timestamp and fault-reporting methods (OR-M4/OR-M5).
