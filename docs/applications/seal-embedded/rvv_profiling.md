# SEAL-embedded — RVV Profiling

> **Note:** All numeric tables on this page are intentionally left as `[PLACEHOLDER]`. Do not publish until the cycle counts are measured and verified. Only the qualitative findings below are grounded in the current notes.

This page collects the memory constraints and performance comparison between the **scalar** and **vector (Vicuna/RVV)** implementations of the SEAL-embedded kernels.

## Measurement Setup

| Item | Value |
| --- | --- |
| Host core | `cv32e40x` |
| Coprocessor | Vicuna (RVV, via CV-X-IF) |
| Memory banks | `MEMORY_BANKS=16` |
| Cycle counter | `mcycle` CSR (`CSR_REG_MCYCLE`) |
| Build | `ARCH ?= rv32imczve32x_zicsr` |
| `[PLACEHOLDER]` | `[PLACEHOLDER]` |

> `[PLACEHOLDER]` — state clock/frequency and whether the XIF pipeline registers affect measured cycles.

## Memory Requirements

Polynomial degree `N` drives memory usage: each kernel operates on vectors of `N` 32-bit words, and several work buffers plus the vector register file region are required simultaneously.

### Qualitative constraints

- Larger `N` requires proportionally more RAM for input/output/work buffers.
- Beyond a certain `N`, the application **runs out of memory** (e.g. `N = 8192` and `N = 16384` reported as out-of-memory).
- A dedicated `vrf` linker section (64 KB) is reserved for the vector register file.

| `N` | Reported status | Notes |
| --- | --- | --- |
| 1024 | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| 2048 | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| 4096 | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| 8192 | Out of memory | `[PLACEHOLDER]` — confirm exact failure |
| 16384 | Out of memory | `[PLACEHOLDER]` — confirm exact failure |

> `[PLACEHOLDER]` — fill in measured peak RAM usage per `N` and the exact cause of the out-of-memory cases (heap vs. VRF vs. linker section overflow).

## Execution Cycles — Scalar vs. Vector

> `[PLACEHOLDER]` — every cell below must be filled from measured `mcycle` data. Report cycles per call and per test case, and state the `N` used.

### Modular arithmetic

| Kernel | Scalar cycles | Vector cycles | Speedup |
| --- | --- | --- | --- |
| Modular add | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Modular negate | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Modular multiply | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| 32-bit add (no carry) | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Mul low / high / wide | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Shift result | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

### Barrett reduction

| Kernel | Scalar cycles | Vector cycles | Speedup |
| --- | --- | --- | --- |
| Barrett reduce (64→32 bit) | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

### Number Theoretic Transform

| Kernel | Scalar cycles | Vector cycles | Speedup |
| --- | --- | --- | --- |
| NTT Cooley-Tukey (CT) | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| NTT CT + gather | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| NTT Korn-Lambiotte (KL) | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| NTT KL with Shoup mul | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

### End-to-end encryption

| Phase | Scalar cycles | Vector cycles | Speedup |
| --- | --- | --- | --- |
| Symmetric encryption | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Asymmetric encryption | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

## Speedup Analysis

> `[PLACEHOLDER]` — compute and discuss speedups from the tables above once data is available.

Suggested items to cover:

- Overall speedup per basic block (vector vs. scalar).
- Which kernels benefit most / least, and why (e.g. memory-bound vs. compute-bound).
- Effect of the XIF pipeline registers / added interface latency on measured cycles.
- Whether results differed at larger `N` (correctness and memory limits).
- `[PLACEHOLDER]` — summary comments.

## Related Documents

- [SEAL-embedded architecture](architecture.md)
- [X-HEEP integration](xheep_integration.md)
- [FPGA synthesis](../../coprocessors/vicuna/fpga_synthesis.md)
