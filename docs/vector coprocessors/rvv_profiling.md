# SEAL-embedded — RVV Profiling

The goal is to **vectorize** the computation-heavy arithmetic kernels with RISC-V Vector (RVV) instructions, executed by the **ANT-V** core (cve2 with a vector extension).
This page reports the performance of the **vector (RVV) implementation** of SEAL-Embedded's CKKS encryption on **ANT-V**, compared with the **scalar** library on the cve2 (CV32E20) core, for three ANT-V configurations (LOW, MEDIUM, HIGH) and three register-grouping settings (LMUL = 1, 2, 4).

> **Values.** The tables below keep the structure of the previous measurement campaign; their values will be filled in once the X-HEEP + ANT-V system is benchmarked.

The NTT is compared against both scalar NTT modes of the library (default one-shot and fast), and four vector NTT variants are compared with each other.

> **Status.** Every vector result is checked element by element against the scalar library (the benchmark reports `BENCH PASSED` only if all outputs are bit-identical). 

The benchmark code, its methodology and how to reproduce the runs are described in the [SEAL_embedded_rvv README](../../sw/applications/SEAL_embedded_rvv/README.md).

## Measurement Setup

| Item | Value |
| --- | --- |
| Scalar core | cve2 / CV32E20 (RV32IMC + Zicsr), `CPU=cv32e20`, `RV32VX=0` |
| Vector core | ANT-V: cve2 with its vector extension (`RV32VX=1`), vector registers memory-mapped in SRAM |
| Memory | 16 SRAM banks, 512 KiB on-chip (`MEMORY_BANKS=16`); 32-bit data memory port shared by scalar and vector accesses |
| Platform | Verilator 4.210 RTL simulation; cycle counts equal those of the same RTL on FPGA (no caches) |
| Counters | `mcycle` / `minstret`, 64 bit. The cost of reading them measured at start-up and subtracted |
| Build | `-march=rv32imczve32x_zicsr -O2`, GCC 13.2; vector instructions only in the `rvv_*` functions |
| Kernels | inline assembly, SEW = 32, LMUL = 1 / 2 / 4, no masked instructions (see `kernels/rvv.h`) |
| SEAL-Embedded settings | `SE_NTT_TYPE 1` (roots computed on the fly), `SE_SK_TYPE 2`, `SE_IFFT_TYPE 0`, `SE_INDEX_MAP_TYPE 1` |
| Repetitions | 1 per measurement: X-HEEP has no caches, so repeated runs give (almost) the same cycles |
| Inputs | identical for scalar and vector (fixed seed; PRNG state and public key restored before every run) |

The measured cycles include all memory effects of the vector unit (vector-register accesses to SRAM, arbitration with scalar loads and stores), since the whole SoC is simulated.

## Tested Configurations

### Hardware

Presets of `scripts/seal_benchmark/common.sh` (`CONFIGS`), built with `make mcu-gen CPU=cv32e20 RV32VX=<0|1> VLEN=<bits>`.

| Name | Core | `RV32VX` | `VLEN` | Datapath width | Vector registers in SRAM (32 × VLEN/8) | 32-bit elements per instruction, LMUL = 1 / 2 / 4 |
| --- | --- | --- | --- | --- | --- | --- |
| CVE2 | cve2 (scalar baseline) | 0 | – | 32 | – | – |
| LOW | ANT-V | 1 | 128 | 32 | 512 B | 4 / 8 / 16 |
| MEDIUM | ANT-V | 1 | 512 | 32 | 2 KiB | 16 / 32 / 64 |
| HIGH | ANT-V | 1 | 2048 | 32 | 8 KiB | 64 / 128 / 256 |

ANT-V's vector datapath is 32 bits wide in every configuration (fracturable adder and multiplier: one SEW = 32 element at a time); VLEN sets how many elements one instruction covers.

### Software

| Parameter | Values |
| --- | --- |
| Ring degree N | 1024, 2048, 4096 |
| RNS primes (SEAL-Embedded default) | 1 (N = 1024, 2048), 3 (N = 4096) |
| LMUL | 1, 2, 4 |
| Scalar NTT baselines | library default **one-shot** mode (roots computed per prime, Barrett multiplication) and **fast** mode (precomputed roots and quotients, lazy Harvey butterflies) |
| Vector NTT used by the encryption | to be chosen per configuration (see [How the NTT is vectorized](#how-the-ntt-is-vectorized)) |

### Benchmarked functions

| Function | Scalar (library) | Vector | Notes |
| --- | --- | --- | --- |
| `poly_add_mod` | `poly_add_mod_inpl` | `rvv_poly_add_mod_inpl` | element-wise |
| `poly_neg_mod` | `poly_neg_mod_inpl` | `rvv_poly_neg_mod_inpl` | element-wise |
| `poly_mul_mod` | `poly_mult_mod_ntt_form_inpl` | `rvv_poly_mul_mod_inpl` | element-wise, Barrett reduction (64→32 bit) |
| `ntt` | `ntt_inpl` (one-shot) | `rvv_ntt_inpl` | the vector NTT used by the encryption (constant geometry, Shoup multiplication) |
| `ntt` vs fast | library fast mode (`ntt_lazy_inpl`) | `rvv_ntt_inpl` | the strongest scalar baseline: it already uses Shoup/Harvey multiplication, so this isolates the gain of vectorization |
| NTT variants | library fast mode | `kl_v1`, `kl_reuse`, `kl_lazy`, `ct` | the four vector NTTs of `kernels/ntt/` |
| `ntt_ct` | `ntt_inpl` (one-shot) | `rvv_ntt_ct_inpl` | classic in-place Cooley-Tukey NTT, Barrett multiplication; for comparison only |
| `ntt_shoup_table` | 64-bit division per twiddle | `rvv_ntt_shoup_table` | twiddle precomputation for `ntt`, one-time cost per prime |
| `ckks_encode_encrypt_sym` | library function | `rvv_ckks_encode_encrypt_sym` | all primes, i.e. the cost of encrypting one message |
| `ckks_encode_encrypt_asym` | library function | `rvv_ckks_encode_encrypt_asym` | all primes |


**Note :** A Cooley-Tukey variant with gather loads was not ported. It's in the todo list. 

### How the NTT is vectorized

The library computes the forward NTT with in-place Cooley-Tukey butterflies: stage h has h groups of N/(2h) butterflies, and all butterflies of a group share one twiddle factor. Vectorizing one group at a time (`ct`) suffers because the groups shrink: in the last stages a group holds 1–2 butterflies, so a full sequence of vector instructions does almost no work.

The vector NTT therefore uses the **constant-geometry (Korn-Lambiotte) formulation**. Every stage does the same thing: for j in [0, N/2), it reads U = x[j] and V = x[j + N/2] with unit-stride loads, computes T = V·w mod q, and writes U + T and U − T interleaved into a second buffer (two stride-2 stores). Only the twiddle changes: w = roots[m + (j mod m)] in the stage with period m. All vectors are full in every stage; the price is that the transform is out of place (a ping-pong buffer of N words). Three further choices give the final speed:

1. **Shoup multiplication.** With a precomputed quotient w′ = ⌊w·2³²/q⌋ per twiddle, T = V·w − ⌊V·w′/2³²⌋·q needs three 32-bit multiplications (`vmul`, `vmulhu`, `vmul`) instead of a full Barrett reduction of a 64-bit product. The quotient table (4N bytes) is computed once per prime (`rvv_ntt_shoup_table`), like the roots.
2. **Twiddles kept in registers (`kl_reuse`).** Each twiddle vector is loaded or built once and reused for every strip that needs it. For stages with m < VL the vector is the same periodic pattern for every strip, built in registers with `vid`, `vand` and `vrgather`. For stages with m ≥ VL the loops are reordered so that all strips using the same twiddle slice run back to back. Memory traffic drops from 6 to about 4 words per butterfly, which matters on memory-bound configurations.
3. **Lazy reduction (`kl_lazy`).** As in the library's fast mode, values stay in [0, 4q) between stages and are fully reduced once at the end: 9 instead of 12 arithmetic instructions per butterfly. This matters where the ALU, not memory, is the bottleneck; on a memory-bound configuration the extra final pass can cost more than it saves.

No instruction uses masks: conditional subtractions are computed as an unsigned minimum (e.g. x mod q = min(x, x − q) for x < 2q), see `kernels/rvv.h`. The four variants, their memory and their source files are described in `sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md`.

## Memory Requirements

- N = 1024, 2048 and 4096 run with all buffers on the 224 KiB heap (`heap_size: 0x38000` in `configs/seal_embedded.hjson`; code, data and stack in the remaining SRAM). The largest use (the firmware prints it as `HEAP,<peak>,<size>`) is to be measured on ANT-V.
- N = 8192 and 16384 were not run in this benchmark; they were previously reported to run out of the 512 KiB of on-chip memory.
- ANT-V keeps its 32 vector registers in SRAM, in the `vrf` linker section (64 KiB at `0x70000`, outside the heap): 32 × VLEN/8 bytes.

## Results

Cells show **vector cycles (speedup over scalar)**. The summary, the NTT comparison, the effect of the optimized NTT and the per-step breakdown use the final vector NTT of each configuration. The LMUL study further down uses the first NTT version (`kl_v1`); in its per-configuration tables the best LMUL of each row is marked in bold.

### Summary: N = 4096, final configuration

Final vector NTT and best LMUL of each configuration. The `ntt_ct` row is from the LMUL study.

| Function (N=4096) | Scalar (cycles) | LOW | MEDIUM | HIGH |
|---|---:|---:|---:|---:|
| `poly_add_mod` | | | | |
| `poly_neg_mod` | | | | |
| `poly_mul_mod` | | | | |
| `ntt` vs one-shot scalar | | | | |
| `ntt` vs fast scalar | | | | |
| `ckks_encode_encrypt_sym` | | | | |
| sym, excl. sampling of `a` | | | | |
| `ckks_encode_encrypt_asym` | | | | |
| `ntt_ct` (Cooley-Tukey) vs one-shot scalar | | | | |

### NTT variants

Each variant against the library's **fast** scalar NTT, one call, first prime. The best LMUL is chosen per cell. The last number in each cell is cycles per butterfly. With one 32-bit word moved per cycle, `kl_v1` is bounded at 6 and `kl_reuse`/`kl_lazy` at about 4.

**N = 1024** (5,120 butterflies). Cells: vector cycles (speedup over the fast scalar NTT, best LMUL, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | | | |
| `kl_reuse` | | | |
| `kl_lazy` | | | |
| `ct` | | | |
| scalar fast mode | | | |

**N = 2048** (11,264 butterflies). Cells: vector cycles (speedup over the fast scalar NTT, best LMUL, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | | | |
| `kl_reuse` | | | |
| `kl_lazy` | | | |
| `ct` | | | |
| scalar fast mode | | | |

**N = 4096** (24,576 butterflies). Cells: vector cycles (speedup over the fast scalar NTT, best LMUL, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | | | |
| `kl_reuse` | | | |
| `kl_lazy` | | | |
| `ct` | | | |
| scalar fast mode | | | |

Memory besides the polynomial (bytes; tables and buffers are reused for every prime):

| Variant | N = 1024 | N = 2048 | N = 4096 | Static | NTT code | Table generation code |
|---|---:|---:|---:|---:|---:|---:|
| Scalar, one-shot (library default) | | | | | | |
| Scalar, fast mode | | | | | | |
| `ct` | | | | | | |
| `kl_v1` | | | | | | |
| `kl_reuse` | | | | | | |
| `kl_lazy` | | | | | | |

The KL variants need roots + Shoup table + ping-pong buffer (12N bytes): at N = 4096, 32 KiB more than the one-shot mode and 16 KiB more than the fast mode. On ANT-V the vector registers (32 × VLEN/8 bytes) take SRAM as well, in the separate `vrf` section.

### Encryption: effect of the optimized NTT

Speedup over the scalar library with the first NTT version (`kl_v1`) → with the final NTT of each configuration, at the same LMUL; in parentheses the reduction in vector cycles.

| Function | N | LOW, LMUL=4 | MEDIUM, LMUL=4 | HIGH, LMUL=2 | HIGH, LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | | | | |
| `ckks_encode_encrypt_sym` | 2048 | | | | |
| `ckks_encode_encrypt_sym` | 4096 | | | | |
| sym, excl. sampling of `a` | 1024 | | | | |
| sym, excl. sampling of `a` | 2048 | | | | |
| sym, excl. sampling of `a` | 4096 | | | | |
| `ckks_encode_encrypt_asym` | 1024 | | | | |
| `ckks_encode_encrypt_asym` | 2048 | | | | |
| `ckks_encode_encrypt_asym` | 4096 | | | | |
| `ntt` (vs one-shot) | 1024 | | | | |
| `ntt` (vs one-shot) | 2048 | | | | |
| `ntt` (vs one-shot) | 4096 | | | | |

### LMUL study: kernels (first NTT version `kl_v1`)

One call, first prime of the modulus chain. The `ntt` rows are `kl_v1`.

#### LOW (VLEN=128)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `poly_add_mod` | 1024 | | | | |
| `poly_add_mod` | 2048 | | | | |
| `poly_add_mod` | 4096 | | | | |
| `poly_neg_mod` | 1024 | | | | |
| `poly_neg_mod` | 2048 | | | | |
| `poly_neg_mod` | 4096 | | | | |
| `poly_mul_mod` | 1024 | | | | |
| `poly_mul_mod` | 2048 | | | | |
| `poly_mul_mod` | 4096 | | | | |
| `ntt` (constant geometry) | 1024 | | | | |
| `ntt` (constant geometry) | 2048 | | | | |
| `ntt` (constant geometry) | 4096 | | | | |
| `ntt_ct` (Cooley-Tukey) | 1024 | | | | |
| `ntt_ct` (Cooley-Tukey) | 2048 | | | | |
| `ntt_ct` (Cooley-Tukey) | 4096 | | | | |

#### MEDIUM (VLEN=512)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `poly_add_mod` | 1024 | | | | |
| `poly_add_mod` | 2048 | | | | |
| `poly_add_mod` | 4096 | | | | |
| `poly_neg_mod` | 1024 | | | | |
| `poly_neg_mod` | 2048 | | | | |
| `poly_neg_mod` | 4096 | | | | |
| `poly_mul_mod` | 1024 | | | | |
| `poly_mul_mod` | 2048 | | | | |
| `poly_mul_mod` | 4096 | | | | |
| `ntt` (constant geometry) | 1024 | | | | |
| `ntt` (constant geometry) | 2048 | | | | |
| `ntt` (constant geometry) | 4096 | | | | |
| `ntt_ct` (Cooley-Tukey) | 1024 | | | | |
| `ntt_ct` (Cooley-Tukey) | 2048 | | | | |
| `ntt_ct` (Cooley-Tukey) | 4096 | | | | |

#### HIGH (VLEN=2048)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `poly_add_mod` | 1024 | | | | |
| `poly_add_mod` | 2048 | | | | |
| `poly_add_mod` | 4096 | | | | |
| `poly_neg_mod` | 1024 | | | | |
| `poly_neg_mod` | 2048 | | | | |
| `poly_neg_mod` | 4096 | | | | |
| `poly_mul_mod` | 1024 | | | | |
| `poly_mul_mod` | 2048 | | | | |
| `poly_mul_mod` | 4096 | | | | |
| `ntt` (constant geometry) | 1024 | | | | |
| `ntt` (constant geometry) | 2048 | | | | |
| `ntt` (constant geometry) | 4096 | | | | |
| `ntt_ct` (Cooley-Tukey) | 1024 | | | | |
| `ntt_ct` (Cooley-Tukey) | 2048 | | | | |
| `ntt_ct` (Cooley-Tukey) | 4096 | | | | |

### LMUL study: encryption (first NTT version `kl_v1`)

Sum over all primes. `sym, excl. sampling of a` is the same total minus `sample_poly_uniform` (SHAKE-256, scalar in both versions), i.e. the part the vector unit can accelerate.

#### LOW (VLEN=128)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | | | | |
| `ckks_encode_encrypt_sym` | 2048 | | | | |
| `ckks_encode_encrypt_sym` | 4096 | | | | |
| sym, excl. sampling of `a` | 1024 | | | | |
| sym, excl. sampling of `a` | 2048 | | | | |
| sym, excl. sampling of `a` | 4096 | | | | |
| `ckks_encode_encrypt_asym` | 1024 | | | | |
| `ckks_encode_encrypt_asym` | 2048 | | | | |
| `ckks_encode_encrypt_asym` | 4096 | | | | |

#### MEDIUM (VLEN=512)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | | | | |
| `ckks_encode_encrypt_sym` | 2048 | | | | |
| `ckks_encode_encrypt_sym` | 4096 | | | | |
| sym, excl. sampling of `a` | 1024 | | | | |
| sym, excl. sampling of `a` | 2048 | | | | |
| sym, excl. sampling of `a` | 4096 | | | | |
| `ckks_encode_encrypt_asym` | 1024 | | | | |
| `ckks_encode_encrypt_asym` | 2048 | | | | |
| `ckks_encode_encrypt_asym` | 4096 | | | | |

#### HIGH (VLEN=2048)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | | | | |
| `ckks_encode_encrypt_sym` | 2048 | | | | |
| `ckks_encode_encrypt_sym` | 4096 | | | | |
| sym, excl. sampling of `a` | 1024 | | | | |
| sym, excl. sampling of `a` | 2048 | | | | |
| sym, excl. sampling of `a` | 4096 | | | | |
| `ckks_encode_encrypt_asym` | 1024 | | | | |
| `ckks_encode_encrypt_asym` | 2048 | | | | |
| `ckks_encode_encrypt_asym` | 4096 | | | | |

### Per-step breakdown (N = 4096, final configuration)

Summed over the 3 primes. `(scalar)` marks steps that run the same scalar code in both versions.
**`ckks_encode_encrypt_sym`**

| Step | Scalar | LOW (LMUL=4, `kl_lazy`) | MEDIUM (LMUL=4, `kl_lazy`) | HIGH (LMUL=4, `kl_reuse`) |
|---|---:|---:|---:|---:|
| `sample_poly_uniform` | | | | |
| `expand_poly_ternary` | | | | |
| `ntt_roots_initialize` | | | | |
| `ntt(s)` | | | | |
| `poly_mul_mod(a*s)` | | | | |
| `poly_neg_mod` | | | | |
| `reduce_set_pte` | | | | |
| `ntt(m+e)` | | | | |
| `poly_add_mod` | | | | |

**`ckks_encode_encrypt_asym`**

| Step | Scalar | LOW (LMUL=4, `kl_lazy`) | MEDIUM (LMUL=4, `kl_lazy`) | HIGH (LMUL=4, `kl_reuse`) |
|---|---:|---:|---:|---:|
| `expand_poly_ternary(u)` | | | | |
| `ntt_roots_initialize` | | | | |
| `ntt(u)` | | | | |
| `poly_mul_mod(pk1*u)` | | | | |
| `poly_mul_mod(pk0*u)` | | | | |
| `reduce_set_e_small` | | | | |
| `ntt(e1)` | | | | |
| `poly_add_mod(c1)` | | | | |
| `reduce_set_pte` | | | | |
| `ntt(m+e0)` | | | | |
| `poly_add_mod(c0)` | | | | |

### One-time setup and encoding

The vector `ntt` needs a Shoup table (one value per twiddle factor) for each prime. Like the NTT roots, it depends only on the prime, so it is computed once and is **not** included in the encryption totals above. With the final configuration it costs, summed over all primes:

| N | LOW (LMUL=4) | MEDIUM (LMUL=4) | HIGH (LMUL=4) |
|---:|---:|---:|---:|
| 1024 | | | |
| 2048 | | | |
| 4096 | | | |

The tables below are from the LMUL study.

#### LOW (VLEN=128)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 1024 | | | | |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 2048 | | | | |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 4096 | | | | |
| `ntt_shoup_table` (setup, all primes) | 1024 | | | | |
| `ntt_shoup_table` (setup, all primes) | 2048 | | | | |
| `ntt_shoup_table` (setup, all primes) | 4096 | | | | |

#### MEDIUM (VLEN=512)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 1024 | | | | |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 2048 | | | | |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 4096 | | | | |
| `ntt_shoup_table` (setup, all primes) | 1024 | | | | |
| `ntt_shoup_table` (setup, all primes) | 2048 | | | | |
| `ntt_shoup_table` (setup, all primes) | 4096 | | | | |

#### HIGH (VLEN=2048)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 1024 | | | | |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 2048 | | | | |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 4096 | | | | |
| `ntt_shoup_table` (setup, all primes) | 1024 | | | | |
| `ntt_shoup_table` (setup, all primes) | 2048 | | | | |
| `ntt_shoup_table` (setup, all primes) | 4096 | | | | |

Encoding (`ckks_encode_base`, double-precision complex IFFT in software, no FPU) is scalar code and costs the same on every configuration: **…** cycles (N = 1024), **…** (N = 2048), **…** (N = 4096). Its steps (IFFT) and the share of encoding, sampling and encryption in one message are in the [scalar profile](../applications/seal-embedded/scalar_profiling.md).

## Best LMUL per Configuration

**Final recommendation (optimized NTT):** _to be determined after benchmarking ANT-V._

With the final NTT, HIGH at two LMUL values (LOW and MEDIUM at their LMUL-study optimum):

| HIGH, final NTT | N = 1024 | N = 2048 | N = 4096 |
|---|---|---|---|
| `ntt` (vs one-shot) | | | |
| `ckks_encode_encrypt_sym` | | | |
| `ckks_encode_encrypt_asym` | | | |

### LMUL study with the first NTT version (`kl_v1`)

Best LMUL (fewest vector cycles) for each function; one value means the same LMUL is best for all three N.

| Function | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
| --- | --- | --- | --- |
| `poly_add_mod`, `poly_neg_mod`, `poly_mul_mod` | | | |
| `ntt` (constant geometry) | | | |
| `ntt_ct` (Cooley-Tukey) | | | |
| `ckks_encode_encrypt_sym` | | | |
| `ckks_encode_encrypt_asym` | | | |

Summary with `kl_v1`: _to be written after benchmarking ANT-V._

## Analysis

_To be written after benchmarking ANT-V._

## Related Documents

- [SEAL-embedded architecture](../applications/seal-embedded/architecture.md)
- [X-HEEP integration](../applications/seal-embedded/xheep_integration.md)
- [SEAL_embedded_rvv benchmark](../../sw/applications/SEAL_embedded_rvv/README.md)
- [FPGA implementation results](implementation/fpga/fpga_REPORT.md)
- [ASIC implementation results](implementation/asic/asic_REPORT.md)
