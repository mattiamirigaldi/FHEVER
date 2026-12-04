# SEAL-embedded — X-HEEP Integration

> **Note:** Sections marked `[PLACEHOLDER]` require measured/verified data that is not yet available. They must be filled in before publication.

This page describes how the SEAL-embedded library is integrated into the X-HEEP software ecosystem and how the build system distinguishes scalar from vector builds.

## Software Ecosystem Overview

SEAL-embedded is built as part of the X-HEEP `sw/` CMake build:

- Library sources live under `sw/SEAL_embedded/lib/`.
- Application(s) and test suites live under `sw/applications/`.
- Vectorized micro-kernels are provided as separate applications under `sw/applications/vv_*` for benchmarking individual basic blocks.

> `[PLACEHOLDER]` — add a short tree diagram of the directories actually used by the SEAL-embedded integration.

## Makefile / Toolchain Changes

To compile for the vector extension (Vicuna coprocessor), the architecture string must be set to:

```makefile
ARCH ?= rv32imczve32x_zicsr
```

### Decoding the architecture string

| Field | Meaning |
| --- | --- |
| `rv32i` | RV32 base integer ISA |
| `m` | Integer multiplication/division |
| `c` | Compressed instructions |
| `zve32x` | Embedded vector extension (32-bit, 32-bit elements) |
| `zicsr` | CSR access instructions |

This `ARCH` value is what enables the compiler to emit RVV instructions that are executed by the Vicuna coprocessor.

> `[PLACEHOLDER]` — note the exact location (file/line) where `ARCH` is defined and whether it is overridden per project.

## Build and Simulation Flow

```bash
# 1. Configure Vicuna
make config-vicuna

# 2. Generate the MCU with the CV32E40X core and 16 memory banks
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16

# 3. Run Verilator with the X-extension enabled
make verilator-sim JOBS=8 FUSESOC_PARAM="--X_EXT=1"
```

> The host core **must** be `cv32e40x` (not `cv32e40px`); see [CV-X-IF integration](../../coprocessors/vicuna/integration_cvxif.md#core-compatibility).

## Scalar vs. Vector Project Structure

Two implementation styles coexist:

| Aspect | Scalar (reference) | Vector (Vicuna/RVV) |
| --- | --- | --- |
| Purpose | Golden/reference correctness | Accelerated execution |
| Kernels | SEAL-embedded scalar functions | `vicuna_*` vector kernels |
| Naming | original SEAL names / `profile_SEAL_*` harnesses | `vicuna_*` kernels + tests |
| Build flag | default `ARCH` | `ARCH ?= rv32imczve32x_zicsr` |
| Source location | `sw/SEAL_embedded/lib/`, `sw/applications/SEAL_embedded/` | `sw/applications/vv_*` |

Both paths are exercised side by side in the benchmarks so that vector results can be checked against the scalar golden model.

### Kernel naming

Vectorized kernels follow a `vicuna_*` naming convention (e.g. `vicuna_add_mod`, `vicuna_mul_mod`, `vicuna_neg_mod`, `vicuna_ntt_korn_lambiotte_shoup`, `vicuna_barrett_reduce_64input_32modulus`).

> `[PLACEHOLDER]` — document the exact CMake targets/projects and any `target_link_libraries` changes needed to link the SEAL-embedded library into the vector applications.

## Configuration and Memory Layout

The SEAL-embedded memory layout is defined in a dedicated configuration file (`configs/seal_embedded.hjson`), which reserves a dedicated **`vrf`** linker section for the vector register file.

| Linker section | Start | Size | Purpose |
| --- | --- | --- | --- |
| `code` | `0x0` | 64 KB | Instructions |
| `data` | `0x10000` | 384 KB | Data / heap / stack |
| `vrf` | `0x70000` | 64 KB | Vector register file region |

The configuration uses 16 RAM banks (32 KB each). See [memory requirements](../../vector%20coprocessors/rvv_profiling.md#memory-requirements) for how this constrains the polynomial degree `N`.

> `[PLACEHOLDER]` — confirm whether the same layout is used for the scalar and vector builds, and note the total available RAM.

## Related Documents

- [SEAL-embedded architecture](architecture.md)
- [Scalar profile (CV32E40X only)](scalar_profiling.md)
- [RVV profiling](../../vector%20coprocessors/rvv_profiling.md)
- [FPGA synthesis](../../coprocessors/vicuna/fpga_synthesis.md)
