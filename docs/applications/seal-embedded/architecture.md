# SEAL-embedded — Library Overview


## Homomorphic Encryption on Edge Devices

**SEAL-embedded** is a homomorphic-encryption (HE) library targeted at resource-constrained **edge devices**. HE allows computation to be performed directly on encrypted data, so the device never needs plaintext access.

Running HE on a microcontroller is demanding because the underlying arithmetic works on **polynomials with large coefficients modulo a prime**. The dominant cost is polynomial multiplication, which is implemented with the Number Theoretic Transform (NTT) and modular arithmetic primitives.

### Goals of the port

- Run SEAL-embedded on the X-HEEP software/hardware ecosystem.
- **Vectorize** the hot arithmetic kernels with RISC-V Vector (RVV) instructions, compiled for the **Vicuna** coprocessor.
- Keep a scalar reference path for correctness comparison.

## Main Cryptographic Phases


| Phase | Description | Key primitives |
| --- | --- | --- |
| Key generation | Generate public/secret keys | Sampling, NTT, modular arithmetic |
| Encoding | Map real/complex data to polynomials | CKKS encoding |
| Encryption | Encrypt plaintext polynomials | NTT, modular multiplication, addition |

## Basic Blocks

The vectorized kernels considered in this work are the building blocks of the phases above.

### Number Theoretic Transform — Cooley-Tukey (CT)

A decimation-in-time NTT used for forward transforms. It decomposes the transform into a butterfly network over stages.

- Input/state: polynomial coefficients modulo `q`.
- Operation: butterflies with twiddle factors (`omegaTable`).
- `[PLACEHOLDER]` — radix / memory layout details.

### Number Theoretic Transform — Korn-Lambiotte (KL)

A decimation-in-frequency NTT variant (Korn–Lambiotte) that is well suited to in-place, cache/register-friendly implementations. A **Shoup** variant uses precomputed Shoup constants to replace modular multiplication with multiply-shift operations.

### Shoup Multiplication

Multiplication modulo `q` in the **Shoup** representation, using a precomputed `omegaTableShoup`. It avoids a full modular reduction per multiply by exploiting a precomputed reciprocal, at the cost of a precomputation table.

| Item | Description |
| --- | --- |
| Input | operand, Shoup constant `w_shoup`, modulo `q` |
| Output | `(a * w) mod q` |
| Benefit | Cheaper than a full Barrett reduction per multiply |

### Barrett Reduction

Reduces a wide (64-bit) intermediate product modulo a 32-bit modulus using the Barrett method with precomputed constants (`const_ratio[0]`, `const_ratio[1]`).

| Item | Description |
| --- | --- |
| Input | 64-bit value represented as two 32-bit words |
| Precomputed | `const_ratio[0]`, `const_ratio[1]`, modulus `q` |
| Output | value reduced modulo `q` |

### Supporting Primitives

| Primitive | Description |
| --- | --- |
| Modular add / sub | Add/subtract modulo `q` |
| Modular negate | `(-a) mod q` |
| Mul low / high / wide | 32×32 multiply variants (low, high, full 64-bit) |
| Shift result | Result scaling |
| Gather / strided access | Data (re)arrangement for NTT stages |

## Data Types and Parameters

> `[PLACEHOLDER]` — describe the modulus `q`, number of primes `nprimes`, and the polynomial degree `N` range used (e.g. 1024, 2048, 4096, ...).

| Parameter | Value | Notes |
| --- | --- | --- |
| Modulus `q` | `[PLACEHOLDER]` | 32-bit prime |
| Polynomial degree `N` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Number of primes `nprimes` | `[PLACEHOLDER]` | Depends on `N` |

## Related Documents

- [X-HEEP integration](xheep_integration.md)
- [RVV profiling](rvv_profiling.md)
- [Vicuna CV-X-IF integration](../../coprocessors/vicuna/integration_cvxif.md)
