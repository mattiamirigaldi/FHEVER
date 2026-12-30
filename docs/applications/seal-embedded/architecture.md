# SEAL-embedded — Library Overview


## Homomorphic Encryption on Edge Devices

**SEAL-embedded** is a homomorphic-encryption (HE) library targeted at resource-constrained **edge devices**. HE allows computation to be performed directly on encrypted data, so the device never needs plaintext access.

Running HE on a microcontroller is demanding because the underlying arithmetic works on **polynomials with large coefficients modulo a prime**. The dominant cost in homomorphic encryption is polynomial multiplication, which is implemented with the Number Theoretic Transform (NTT) and modular arithmetic primitives.

### Goals of the port

Run SEAL-embedded on the X-HEEP software/hardware ecosystem.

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
- Radix / memory layout: radix-2, in place. The `N` coefficients go through `log2 N` stages of `N/2` butterflies. The distance `t` between the two inputs of a butterfly starts at `N/2` and halves at every stage. The output is in bit-reversed (scrambled) order.
- Roots: selected with `SE_NTT_TYPE` in `user_defines.h`: `0` computed on the fly, `1` computed once per prime (*one-shot*, the default, `4N` bytes of RAM), `2` loaded from flash, `3` loaded *fast* (roots and Shoup quotients, `8N` bytes, Harvey butterflies with values kept in `[0, 4q)`).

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

The ciphertext modulus is the product of `nprimes` primes (RNS form): every polynomial is stored as `nprimes` residue polynomials, one per prime `q`, and the library processes one prime at a time. Coefficients are stored as 32-bit words (`ZZ` = `uint32_t`). This work uses the library's preset parameters (`set_parms_ckks` in `parameters.c`) for `N` = 1024, 2048 and 4096, for which the library provides precomputed keys and tables.

| Parameter | Value | Notes |
| --- | --- | --- |
| Modulus `q` | 27-bit prime 134012929 for `N` = 1024, 2048; 30-bit primes (1053818881, 1054015489, 1054212097) for `N` = 4096 | 32-bit prime, `q < 2^30` |
| Polynomial degree `N` | 1024, 2048, 4096 | Scale `Δ` = 2^20 for `N` = 1024, 2^25 for `N` = 2048 and 4096 |
| Number of primes `nprimes` | 1 for `N` = 1024 and 2048; 3 for `N` = 4096 | Depends on `N` |

## Related Documents

- [X-HEEP integration](xheep_integration.md)
- [Scalar profile (CV32E40X only)](scalar_profiling.md)
- [RVV profiling](../../vector%20coprocessors/rvv_profiling.md)
- [Vicuna CV-X-IF integration](../../vector%20coprocessors/integration_cvxif.md)
