# SEAL-embedded — X-HEEP Integration

> **Note:** Sections marked `[PLACEHOLDER]` require measured/verified data that is not yet available. They must be filled in before publication.

This page describes how the SEAL-embedded library is integrated into the X-HEEP software ecosystem and how the build system distinguishes scalar from vector builds.

## Software Ecosystem Overview

SEAL-embedded is built as part of the X-HEEP `sw/` CMake build:

- Library sources live under `sw/SEAL_embedded/lib/`.
- Application(s) and test suites live under `sw/applications/`.
- The vectorized kernels and their benchmark live in `sw/applications/SEAL_embedded_rvv/` (`kernels/` holds only RVV code).

> `[PLACEHOLDER]` — add a short tree diagram of the directories actually used by the SEAL-embedded integration.

## Makefile / Toolchain Changes

To compile for the vector extension (ANT-V), the architecture string must be set to:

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

This `ARCH` value is what enables the compiler to emit RVV instructions that are executed by ANT-V's vector unit.

> `[PLACEHOLDER]` — note the exact location (file/line) where `ARCH` is defined and whether it is overridden per project.

## Build and Simulation Flow

```bash
# 1. Generate the MCU with the cve2 core and 16 memory banks:
#    RV32VX=1 enables ANT-V's vector extension (VLEN in bits), RV32VX=0 is the scalar cve2
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048

# 2. Build the Verilator model
make verilator-sim
```

> `RV32VX` and `VLEN` are used only with `CPU=cv32e20`. The benchmark scripts in `scripts/seal_benchmark/` run these steps for the presets CVE2 (scalar) and VLEN2048 / VLEN4096 (ANT-V).

## Scalar vs. Vector Project Structure

Two implementation styles coexist:

| Aspect | Scalar (reference) | Vector (ANT-V/RVV) |
| --- | --- | --- |
| Purpose | Golden/reference correctness | Accelerated execution |
| Kernels | SEAL-embedded scalar functions | `rvv_*` vector kernels |
| Naming | original SEAL names / `profile_SEAL_*` harnesses | `rvv_` + name of the library function replaced |
| Build flag | default `ARCH` | `ARCH ?= rv32imczve32x_zicsr` |
| Source location | `sw/SEAL_embedded/lib/`, `sw/applications/SEAL_embedded/` | `sw/applications/SEAL_embedded_rvv/kernels/` |

Both paths are exercised side by side in the benchmarks so that vector results can be checked against the scalar golden model.

### Kernel naming

Vectorized kernels are drop-in replacements named after the library function they replace, with an `rvv_` prefix (e.g. `rvv_poly_add_mod_inpl`, `rvv_poly_neg_mod_inpl`, `rvv_poly_mul_mod_inpl`, `rvv_ntt_inpl`, `rvv_ckks_encode_encrypt_sym`).

> `[PLACEHOLDER]` — document the exact CMake targets/projects and any `target_link_libraries` changes needed to link the SEAL-embedded library into the vector applications.

## Configuration and Memory Layout

The SEAL-embedded memory layout is defined in a dedicated configuration file (`configs/seal_embedded.hjson`), which reserves a dedicated **`vrf`** linker section for the vector register file.

| Linker section | Start | Size | Purpose |
| --- | --- | --- | --- |
| `code` | `0x0` | 64 KB | Instructions |
| `data` | `0x10000` | 384 KB | Data / heap / stack |
| `vrf` | `0x70000` | 64 KB | ANT-V vector register file (32 × VLEN/8 bytes used) |

The configuration uses 16 RAM banks (32 KB each). See [memory requirements](../../vector%20coprocessors/rvv_profiling.md#memory-requirements) for how this constrains the polynomial degree `N`.

> `[PLACEHOLDER]` — confirm whether the same layout is used for the scalar and vector builds, and note the total available RAM.

## Related Documents

- [SEAL-embedded architecture](architecture.md)
- [Scalar profile (cve2)](scalar_profiling.md)
- [RVV profiling](../../vector%20coprocessors/rvv_profiling.md)
- [FPGA implementation results](../../vector%20coprocessors/implementation/fpga/fpga_REPORT.md)
