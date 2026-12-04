# SEAL-embedded — RVV Profiling

The goal is to **vectorize** the computation-heavy arithmetic kernels with RISC-V Vector (RVV) instructions, compiled for the **Vicuna** coprocessor.
This page reports the performance of the **vector (RVV) implementation** of SEAL-Embedded's CKKS encryption on the **Vicuna** coprocessor, compared with the **scalar** library on the CV32E40X host core, for three Vicuna configurations (LOW, MEDIUM, HIGH) and three register-grouping settings (LMUL = 1, 2, 4). 

The NTT is compared against both scalar NTT modes of the library (default one-shot and fast), and four vector NTT variants are compared with each other.

> **Status.** Every vector result was checked element by element against the scalar library and is bit-identical. 

The benchmark code, its methodology and how to reproduce the runs are described in the [SEAL_embedded_rvv README](../../sw/applications/SEAL_embedded_rvv/README.md).

## Measurement Setup

| Item | Value |
| --- | --- |
| Host core | CV32E40X (RV32IMC + Zicsr), X-IF enabled (`X_EXT=1`) |
| Coprocessor | Vicuna (RVV Zve32x) on the CV-X-IF interface, with the X-IF issue buffer between host and Vicuna |
| Memory | 16 SRAM banks, 512 KiB on-chip (`MEMORY_BANKS=16`); Vicuna memory interface 32 bit (`XIF_MEM_W = 32`) |
| Platform | Verilator 4.210 RTL simulation; cycle counts equal those of the same RTL on FPGA (no caches) |
| Counters | `mcycle` / `minstret`, 64 bit. The cost of reading them measured at start-up and subtracted |
| Build | `-march=rv32imczve32x_zicsr -O2`, GCC 13.2; vector instructions only in the `rvv_*` functions |
| Kernels | inline assembly, SEW = 32, LMUL = 1 / 2 / 4, no masked instructions (see [Analysis](#analysis)) |
| SEAL-Embedded settings | `SE_NTT_TYPE 1` (roots computed on the fly), `SE_SK_TYPE 2`, `SE_IFFT_TYPE 0`, `SE_INDEX_MAP_TYPE 1` |
| Repetitions | 1 per measurement: without caches, repeated runs differ by at most 2 cycles |
| Inputs | identical for scalar and vector (fixed seed; PRNG state and public key restored before every run) |

The measured cycles include all host–Vicuna interface effects (instruction offload over X-IF, issue buffer, result handshake), since the whole SoC is simulated.

## Tested Configurations

### Vicuna

| Name | `VPROC_CONFIG` | `VREG_W` (VLEN) | `VPORT_POLICY` | Pipelines (width in bits) | ALU width | Multiplier width | 32-bit elements per instruction, LMUL = 1 / 2 / 4 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| LOW | `compact` | 128 | `some` | 1: `{32}` (all units) | 32 | 32 | 4 / 8 / 16 |
| MEDIUM | `dual` | 512 | `few` | 2: `{32, 128}` (LSU+ALU+ELEM / MUL+SLD) | 32 | 128 | 16 / 32 / 64 |
| HIGH | `triple` | 2048 | `some` | 3: `{32, 1024, 1024}` (LSU / ALU+ELEM / MUL+SLD) | 1024 | 1024 | 64 / 128 / 256 |

Pipeline widths are those of the generated `vproc_config.sv` that was simulated. In MEDIUM the ALU shares the 32-bit load/store pipeline; only multiplications and slides run 128 bits wide.

### Software

| Parameter | Values |
| --- | --- |
| Ring degree N | 1024, 2048, 4096 |
| RNS primes (SEAL-Embedded default) | 1 (N = 1024, 2048), 3 (N = 4096) |
| LMUL | 1, 2, 4 |
| Scalar NTT baselines | library default **one-shot** mode (roots computed per prime, Barrett multiplication) and **fast** mode (precomputed roots and quotients, lazy Harvey butterflies) |
| Vector NTT used by the encryption | `kl_lazy` on LOW and MEDIUM, `kl_reuse` on HIGH (see [How the NTT is vectorized](#how-the-ntt-is-vectorized)) |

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

The library computes the forward NTT with in-place Cooley-Tukey butterflies: stage h has h groups of N/(2h) butterflies, and all butterflies of a group share one twiddle factor. Vectorizing one group at a time (`ct`) fails because the groups shrink: in the last stages a group holds 1–2 butterflies, so a full sequence of vector instructions does almost no work, and `ct` is slower than the scalar code.

The vector NTT therefore uses the **constant-geometry (Korn-Lambiotte) formulation**. Every stage does the same thing: for j in [0, N/2), it reads U = x[j] and V = x[j + N/2] with unit-stride loads, computes T = V·w mod q, and writes U + T and U − T interleaved into a second buffer (two stride-2 stores). Only the twiddle changes: w = roots[m + (j mod m)] in the stage with period m. All vectors are full in every stage; the price is that the transform is out of place (a ping-pong buffer of N words). Three further choices give the final speed:

1. **Shoup multiplication.** With a precomputed quotient w′ = ⌊w·2³²/q⌋ per twiddle, T = V·w − ⌊V·w′/2³²⌋·q needs three 32-bit multiplications (`vmul`, `vmulhu`, `vmul`) instead of a full Barrett reduction of a 64-bit product. The quotient table (4N bytes) is computed once per prime (`rvv_ntt_shoup_table`), like the roots.
2. **Twiddles kept in registers (`kl_reuse`).** Each twiddle vector is loaded or built once and reused for every strip that needs it. For stages with m < VL the vector is the same periodic pattern for every strip, built in registers with `vid`, `vand` and `vrgather`. For stages with m ≥ VL the loops are reordered so that all strips using the same twiddle slice run back to back. Memory traffic drops from 6 to about 4 words per butterfly; this matters on HIGH, which is limited by Vicuna's 32-bit memory interface.
3. **Lazy reduction (`kl_lazy`).** As in the library's fast mode, values stay in [0, 4q) between stages and are fully reduced once at the end: 9 instead of 12 arithmetic instructions per butterfly. This matters on LOW and MEDIUM, whose 32-bit ALU pipelines are the bottleneck. On memory-bound HIGH the extra final pass costs more than it saves, so HIGH uses `kl_reuse`.

No instruction uses masks: conditional subtractions are computed as an unsigned minimum (e.g. x mod q = min(x, x − q) for x < 2q), see [Analysis](#analysis). The four variants, their memory and their source files are described in `sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md`.

## Memory Requirements

- N = 1024, 2048 and 4096 run with all buffers on the 256 KiB heap (code, data and stack in the remaining SRAM).
- N = 8192 and 16384 were not run in this benchmark; they were previously reported to run out of the 512 KiB of on-chip memory.
- Vicuna keeps its vector registers in its own register file; the `vrf` linker section (64 KiB at `0x70000`) is only used by the earlier CVE2-V design.

## Results

Cells show **vector cycles (speedup over scalar)**. The summary, the NTT comparison, the effect of the optimized NTT and the per-step breakdown use the final vector NTT (`kl_lazy` on LOW and MEDIUM, `kl_reuse` on HIGH). The LMUL study further down was measured with the first NTT version (`kl_v1`); in its per-configuration tables the best LMUL of each row is in bold.

### Summary: N = 4096, final configuration

Vector NTT `kl_lazy` (LOW, MEDIUM) or `kl_reuse` (HIGH); best LMUL of each configuration. The `ntt_ct` row is from the LMUL study.

| Function (N=4096) | Scalar (cycles) | LOW | MEDIUM | HIGH |
|---|---:|---:|---:|---:|
| `poly_add_mod` | 90,123–98,315 | 36,615 (2.46×, LMUL=4) | 27,591 (3.27×, LMUL=4) | 13,622 (7.22×, LMUL=4) |
| `poly_neg_mod` | 69,641 | 28,934 (2.41×, LMUL=4) | 22,598 (3.08×, LMUL=4) | 9,304 (7.49×, LMUL=4) |
| `poly_mul_mod` | 200,713 | 142,092 (1.41×, LMUL=4) | 86,028 (2.33×, LMUL=4) | 17,308 (11.60×, LMUL=4) |
| `ntt` vs one-shot scalar | 2,265,512 | 474,087 (4.78×, LMUL=4) | 340,344 (6.66×, LMUL=4) | 135,002 (16.78×, LMUL=4) |
| `ntt` vs fast scalar | 915,622–929,833 | 474,087 (1.96×, LMUL=4) | 340,344 (2.73×, LMUL=4) | 135,002 (6.78×, LMUL=4) |
| `ckks_encode_encrypt_sym` | 41,622,025 | 30,322,672 (1.37×, LMUL=4) | 29,306,518 (1.42×, LMUL=4) | 27,786,646 (1.50×, LMUL=4) |
| sym, excl. sampling of `a` | 17,819,989 | 6,520,633 (2.73×, LMUL=4) | 5,504,479 (3.24×, LMUL=4) | 3,984,610 (4.47×, LMUL=4) |
| `ckks_encode_encrypt_asym` | 25,380,055 | 8,551,990 (2.97×, LMUL=4) | 6,958,351 (3.65×, LMUL=4) | 4,614,295 (5.50×, LMUL=4) |
| `ntt_ct` (Cooley-Tukey) vs one-shot scalar | 2,265,512 | 2,726,032 (0.83×, LMUL=2) | 3,192,976 (0.71×, LMUL=1) | 2,275,600 (1.00×, LMUL=1) |

### NTT variants

Each variant against the library's **fast** scalar NTT, one call, first prime. The best LMUL is chosen per cell. The last number in each cell is cycles per butterfly: the fast scalar NTT needs about 38, and Vicuna's 32-bit memory interface bounds `kl_v1` at 6 and `kl_reuse`/`kl_lazy` at about 4.

**N = 1024** (5,120 butterflies). Cells: vector cycles (speedup over the fast scalar NTT, best LMUL, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | 124,517 (1.59×, LMUL=4, 24.3) | 95,646 (2.07×, LMUL=4, 18.7) | 52,126 (3.80×, LMUL=1, 10.2) |
| `kl_reuse` | 106,103 (1.84×, LMUL=4, 20.7) | 90,306 (2.19×, LMUL=2, 17.6) | 34,418 (5.67×, LMUL=2, 6.7) |
| `kl_lazy` | 101,962 (1.91×, LMUL=4, 19.9) | 83,635 (2.37×, LMUL=2, 16.3) | 36,135 (5.40×, LMUL=2, 7.1) |
| `ct` | 622,538 (0.32×, LMUL=2, 121.6) | 755,978 (0.26×, LMUL=1, 147.7) | 559,530 (0.35×, LMUL=1, 109.3) |
| scalar fast mode | 195,251–197,820 (38.1) | | |

**N = 2048** (11,264 butterflies). Cells: vector cycles (speedup over the fast scalar NTT, best LMUL, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | 280,815 (1.53×, LMUL=4, 24.9) | 206,616 (2.08×, LMUL=4, 18.3) | 105,476 (4.08×, LMUL=2, 9.4) |
| `kl_reuse` | 239,520 (1.77×, LMUL=4, 21.3) | 189,381 (2.24×, LMUL=4, 16.8) | 72,863 (5.82×, LMUL=2, 6.5) |
| `kl_lazy` | 220,153 (1.93×, LMUL=4, 19.5) | 165,354 (2.56×, LMUL=4, 14.7) | 71,434 (5.94×, LMUL=2, 6.3) |
| `ct` | 1,303,444 (0.33×, LMUL=2, 115.7) | 1,553,364 (0.28×, LMUL=1, 137.9) | 1,127,412 (0.38×, LMUL=1, 100.1) |
| scalar fast mode | 424,132–430,309 (37.7) | | |

**N = 4096** (24,576 butterflies). Cells: vector cycles (speedup over the fast scalar NTT, best LMUL, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | 592,321 (1.57×, LMUL=4, 24.1) | 430,538 (2.16×, LMUL=4, 17.5) | 199,582 (4.66×, LMUL=2, 8.1) |
| `kl_reuse` | 500,688 (1.83×, LMUL=4, 20.4) | 383,845 (2.39×, LMUL=4, 15.6) | 134,958 (6.78×, LMUL=4, 5.5) |
| `kl_lazy` | 474,087 (1.93×, LMUL=4, 19.3) | 340,344 (2.69×, LMUL=4, 13.8) | 142,077 (6.44×, LMUL=4, 5.8) |
| `ct` | 2,723,742 (0.34×, LMUL=2, 110.8) | 3,189,662 (0.29×, LMUL=1, 129.8) | 2,271,646 (0.41×, LMUL=1, 92.4) |
| scalar fast mode | 915,674–930,036 (37.3) | | |

Memory besides the polynomial (bytes; tables and buffers are reused for every prime):

| Variant | N = 1024 | N = 2048 | N = 4096 | Static | NTT code | Table generation code |
|---|---:|---:|---:|---:|---:|---:|
| Scalar, one-shot (library default) | 4,096 | 8,192 | 16,384 | 0 | 450 | 980 |
| Scalar, fast mode | 8,192 | 16,384 | 32,768 | 0 | 286 | – (tables in flash, 8N B per prime) |
| `ct` | 4,096 | 8,192 | 16,384 | 0 | 298 | 980 |
| `kl_v1` | 12,288 | 24,576 | 49,152 | 32–2,048 (VLEN·LMUL/4) | 390 | 1,054 |
| `kl_reuse` | 12,288 | 24,576 | 49,152 | 0 | 500 | 1,054 |
| `kl_lazy` | 12,288 | 24,576 | 49,152 | 0 | 530 | 1,054 |

The KL variants need roots + Shoup table + ping-pong buffer (12N bytes): at N = 4096, 32 KiB more than the one-shot mode and 16 KiB more than the fast mode.

### Encryption: effect of the optimized NTT

Speedup over the scalar library with the first NTT version (`kl_v1`) → with the final NTT (`kl_lazy` on LOW/MEDIUM, `kl_reuse` on HIGH), at the same LMUL; in parentheses the reduction in vector cycles.

| Function | N | LOW, LMUL=4 | MEDIUM, LMUL=4 | HIGH, LMUL=2 | HIGH, LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | 1.41× → **1.45×** (−2 %) | 1.47× → **1.49×** (−1 %) | 1.57× → **1.61×** (−2 %) | 1.53× → **1.60×** (−4 %) |
| `ckks_encode_encrypt_sym` | 2048 | 1.44× → **1.49×** (−3 %) | 1.52× → **1.55×** (−2 %) | 1.64× → **1.67×** (−2 %) | 1.62× → **1.67×** (−3 %) |
| `ckks_encode_encrypt_sym` | 4096 | 1.34× → **1.37×** (−2 %) | 1.39× → **1.42×** (−2 %) | 1.48× → **1.50×** (−1 %) | 1.48× → **1.50×** (−2 %) |
| sym, excl. sampling of `a` | 1024 | 2.35× → **2.56×** (−8 %) | 2.72× → **2.87×** (−5 %) | 3.52× → **3.90×** (−10 %) | 3.17× → **3.83×** (−17 %) |
| sym, excl. sampling of `a` | 2048 | 2.38× → **2.65×** (−10 %) | 2.82× → **3.08×** (−8 %) | 3.78× → **4.12×** (−8 %) | 3.63× → **4.13×** (−12 %) |
| sym, excl. sampling of `a` | 4096 | 2.46× → **2.73×** (−10 %) | 2.95× → **3.24×** (−9 %) | 4.07× → **4.41×** (−8 %) | 4.04× → **4.47×** (−10 %) |
| `ckks_encode_encrypt_asym` | 1024 | 2.53× → **2.79×** (−9 %) | 3.02× → **3.21×** (−6 %) | 4.17× → **4.75×** (−12 %) | 3.66× → **4.64×** (−21 %) |
| `ckks_encode_encrypt_asym` | 2048 | 2.55× → **2.88×** (−12 %) | 3.12× → **3.46×** (−10 %) | 4.50× → **5.02×** (−10 %) | 4.28× → **5.04×** (−15 %) |
| `ckks_encode_encrypt_asym` | 4096 | 2.64× → **2.97×** (−11 %) | 3.27× → **3.65×** (−10 %) | 4.88× → **5.40×** (−10 %) | 4.83× → **5.50×** (−12 %) |
| `ntt` (vs one-shot) | 1024 | 3.84× → **4.68×** (−18 %) | 5.05× → **5.70×** (−11 %) | 9.08× → **13.87×** (−35 %) | 7.05× → **12.42×** (−43 %) |
| `ntt` (vs one-shot) | 2048 | 3.72× → **4.74×** (−21 %) | 5.08× → **6.31×** (−20 %) | 10.15× → **14.32×** (−29 %) | 9.18× → **14.22×** (−35 %) |
| `ntt` (vs one-shot) | 4096 | 3.83× → **4.78×** (−20 %) | 5.28× → **6.66×** (−21 %) | 11.50× → **16.06×** (−28 %) | 11.36× → **16.78×** (−32 %) |

### LMUL study: kernels (first NTT version `kl_v1`)

One call, first prime of the modulus chain. The `ntt` rows are `kl_v1`.

#### LOW (VLEN=128)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `poly_add_mod` | 1024 | 22,539–24,587 | 25,095 (0.98×) | 14,087 (1.75×) | **9,095 (2.48×)** |
| `poly_add_mod` | 2048 | 45,067–49,163 | 50,182 (0.98×) | 28,166 (1.75×) | **18,184 (2.48×)** |
| `poly_add_mod` | 4096 | 90,123–98,315 | 100,358 (0.98×) | 56,326 (1.75×) | **36,360 (2.48×)** |
| `poly_neg_mod` | 1024 | 17,417–17,418 | 20,486 (0.85×) | 11,270 (1.55×) | **7,301 (2.39×)** |
| `poly_neg_mod` | 2048 | 34,825–34,826 | 40,968 (0.85×) | 22,536 (1.55×) | **14,599 (2.39×)** |
| `poly_neg_mod` | 4096 | 69,641–69,642 | 81,928 (0.85×) | 45,064 (1.55×) | **29,191 (2.39×)** |
| `poly_mul_mod` | 1024 | 50,185–52,233 | 79,372 (0.63×) | 47,884 (1.05×) | **35,469 (1.47×)** |
| `poly_mul_mod` | 2048 | 100,361–104,457 | 158,732 (0.63×) | 95,756 (1.05×) | **70,925 (1.47×)** |
| `poly_mul_mod` | 4096 | 200,713–208,905 | 317,452 (0.63×) | 191,500 (1.05×) | **141,837 (1.47×)** |
| `ntt` (constant geometry) | 1024 | 477,538 | 303,978 (1.57×) | 178,095 (2.68×) | **124,276 (3.84×)** |
| `ntt` (constant geometry) | 2048 | 1,043,845 | 689,781 (1.51×) | 403,834 (2.58×) | **280,319 (3.72×)** |
| `ntt` (constant geometry) | 4096 | 2,265,512 | 1,457,544 (1.55×) | 852,365 (2.66×) | **591,634 (3.83×)** |
| `ntt_ct` (Cooley-Tukey) | 1024 | 477,538 | 684,158 (0.70×) | **623,230 (0.77×)** | 790,538 (0.60×) |
| `ntt_ct` (Cooley-Tukey) | 2048 | 1,043,845 | 1,464,455 (0.71×) | **1,304,711 (0.80×)** | 1,624,404 (0.64×) |
| `ntt_ct` (Cooley-Tukey) | 4096 | 2,265,512 | 3,121,296 (0.73×) | **2,726,032 (0.83×)** | 3,335,582 (0.68×) |

#### MEDIUM (VLEN=512)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `poly_add_mod` | 1024 | 22,539–24,587 | 10,887 (2.26×) | 7,655 (3.21×) | **6,887 (3.27×)** |
| `poly_add_mod` | 2048 | 45,067–49,163 | 21,766 (2.26×) | 15,302 (3.21×) | **13,768 (3.27×)** |
| `poly_add_mod` | 4096 | 90,123–98,315 | 43,526 (2.26×) | 30,598 (3.21×) | **27,528 (3.27×)** |
| `poly_neg_mod` | 1024 | 17,417–17,418 | 8,966 (1.94×) | 6,182 (2.82×) | **5,669 (3.07×)** |
| `poly_neg_mod` | 2048 | 34,825–34,826 | 17,928 (1.94×) | 12,360 (2.82×) | **11,335 (3.07×)** |
| `poly_neg_mod` | 4096 | 69,641–69,642 | 35,848 (1.94×) | 24,712 (2.82×) | **22,663 (3.07×)** |
| `poly_mul_mod` | 1024 | 50,185–52,233 | 31,884 (1.57×) | 23,468 (2.14×) | **21,501 (2.43×)** |
| `poly_mul_mod` | 2048 | 100,361–104,457 | 63,756 (1.57×) | 46,924 (2.14×) | **42,989 (2.43×)** |
| `poly_mul_mod` | 4096 | 200,713–208,905 | 127,500 (1.57×) | 93,836 (2.14×) | **85,965 (2.43×)** |
| `ntt` (constant geometry) | 1024 | 477,538 | 134,836 (3.54×) | 100,009 (4.77×) | **94,526 (5.05×)** |
| `ntt` (constant geometry) | 2048 | 1,043,845 | 303,551 (3.44×) | 222,916 (4.68×) | **205,465 (5.08×)** |
| `ntt` (constant geometry) | 4096 | 2,265,512 | 642,322 (3.53×) | 469,335 (4.83×) | **429,404 (5.28×)** |
| `ntt_ct` (Cooley-Tukey) | 1024 | 477,538 | **756,862 (0.63×)** | 1,048,062 (0.46×) | 1,884,490 (0.25×) |
| `ntt_ct` (Cooley-Tukey) | 2048 | 1,043,845 | **1,555,079 (0.67×)** | 2,126,983 (0.49×) | 3,797,716 (0.27×) |
| `ntt_ct` (Cooley-Tukey) | 4096 | 2,265,512 | **3,192,976 (0.71×)** | 4,315,792 (0.52×) | 7,653,022 (0.30×) |

#### HIGH (VLEN=2048)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `poly_add_mod` | 1024 | 22,539–24,587 | 4,407 (5.58×) | 3,743 (6.57×) | **3,407 (6.62×)** |
| `poly_add_mod` | 2048 | 45,067–49,163 | 8,806 (5.58×) | 7,478 (6.57×) | **6,808 (6.62×)** |
| `poly_add_mod` | 4096 | 90,123–98,315 | 17,606 (5.58×) | 14,950 (6.58×) | **13,608 (6.62×)** |
| `poly_neg_mod` | 1024 | 17,417–17,418 | 3,158 (5.52×) | 2,606 (6.68×) | **2,333 (7.47×)** |
| `poly_neg_mod` | 2048 | 34,825–34,826 | 6,312 (5.52×) | 5,208 (6.69×) | **4,663 (7.47×)** |
| `poly_neg_mod` | 4096 | 69,641–69,642 | 12,616 (5.52×) | 10,408 (6.69×) | **9,319 (7.47×)** |
| `poly_mul_mod` | 1024 | 50,185–52,233 | 6,956 (7.21×) | 5,196 (9.66×) | **4,333 (12.05×)** |
| `poly_mul_mod` | 2048 | 100,361–104,457 | 13,900 (7.22×) | 10,380 (9.67×) | **8,653 (12.07×)** |
| `poly_mul_mod` | 4096 | 200,713–208,905 | 27,788 (7.22×) | 20,748 (9.67×) | **17,293 (12.08×)** |
| `ntt` (constant geometry) | 1024 | 477,538 | **51,006 (9.36×)** | 52,583 (9.08×) | 67,708 (7.05×) |
| `ntt` (constant geometry) | 2048 | 1,043,845 | 109,721 (9.51×) | **102,814 (10.15×)** | 113,695 (9.18×) |
| `ntt` (constant geometry) | 4096 | 2,265,512 | 220,508 (10.27×) | **196,945 (11.50×)** | 199,494 (11.36×) |
| `ntt_ct` (Cooley-Tukey) | 1024 | 477,538 | **560,526 (0.85×)** | 846,130 (0.56×) | 1,428,618 (0.33×) |
| `ntt_ct` (Cooley-Tukey) | 2048 | 1,043,845 | **1,129,399 (0.92×)** | 1,698,647 (0.61×) | 2,862,656 (0.36×) |
| `ntt_ct` (Cooley-Tukey) | 4096 | 2,265,512 | **2,275,600 (1.00×)** | 3,410,176 (0.66×) | 5,736,270 (0.39×) |

### LMUL study: encryption (first NTT version `kl_v1`)

Sum over all primes. `sym, excl. sampling of a` is the same total minus `sample_poly_uniform` (SHAKE-256, scalar in both versions), i.e. the part the vector unit can accelerate.

#### LOW (VLEN=128)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | 2,574,991 | 2,254,761 (1.14×) | 1,951,411 (1.32×) | **1,823,011 (1.41×)** |
| `ckks_encode_encrypt_sym` | 2048 | 5,281,813 | 4,627,543 (1.14×) | 3,952,481 (1.34×) | **3,663,951 (1.44×)** |
| `ckks_encode_encrypt_sym` | 4096 | 41,622,025 | 37,097,395 (1.12×) | 32,847,313 (1.27×) | **31,032,085 (1.34×)** |
| sym, excl. sampling of `a` | 1024 | 1,307,487–1,307,488 | 987,257 (1.32×) | 683,907 (1.91×) | **555,508 (2.35×)** |
| sym, excl. sampling of `a` | 2048 | 2,792,280–2,792,281 | 2,138,010 (1.31×) | 1,462,948 (1.91×) | **1,174,419 (2.38×)** |
| sym, excl. sampling of `a` | 4096 | 17,819,986–17,819,989 | 13,295,356 (1.34×) | 9,045,274 (1.97×) | **7,230,049 (2.46×)** |
| `ckks_encode_encrypt_asym` | 1024 | 1,848,643 | 1,388,539 (1.33×) | 926,026 (2.00×) | **730,804 (2.53×)** |
| `ckks_encode_encrypt_asym` | 2048 | 3,963,360 | 3,022,377 (1.31×) | 1,994,808 (1.99×) | **1,556,765 (2.55×)** |
| `ckks_encode_encrypt_asym` | 4096 | 25,380,055 | 18,835,426 (1.35×) | 12,370,447 (2.05×) | **9,616,117 (2.64×)** |

#### MEDIUM (VLEN=512)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | 2,574,991 | 1,843,453 (1.40×) | 1,759,399 (1.46×) | **1,747,459 (1.47×)** |
| `ckks_encode_encrypt_sym` | 2048 | 5,281,813 | 3,709,035 (1.42×) | 3,518,965 (1.50×) | **3,479,935 (1.52×)** |
| `ckks_encode_encrypt_sym` | 4096 | 41,622,025 | 31,329,775 (1.33×) | 30,119,053 (1.38×) | **29,847,685 (1.39×)** |
| sym, excl. sampling of `a` | 1024 | 1,307,487–1,307,488 | 575,949 (2.27×) | 491,895 (2.66×) | **479,956 (2.72×)** |
| sym, excl. sampling of `a` | 2048 | 2,792,280–2,792,281 | 1,219,502 (2.29×) | 1,029,432 (2.71×) | **990,403 (2.82×)** |
| sym, excl. sampling of `a` | 4096 | 17,819,986–17,819,989 | 7,527,736 (2.37×) | 6,317,014 (2.82×) | **6,045,649 (2.95×)** |
| `ckks_encode_encrypt_asym` | 1024 | 1,848,643 | 757,913 (2.44×) | 630,168 (2.93×) | **611,692 (3.02×)** |
| `ckks_encode_encrypt_asym` | 2048 | 3,963,360 | 1,617,287 (2.45×) | 1,328,854 (2.98×) | **1,269,173 (3.12×)** |
| `ckks_encode_encrypt_asym` | 4096 | 25,380,055 | 10,020,028 (2.53×) | 8,183,977 (3.10×) | **7,770,109 (3.27×)** |

#### HIGH (VLEN=2048)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ckks_encode_encrypt_sym` | 1024 | 2,574,991 | **1,638,625 (1.57×)** | 1,638,811 (1.57×) | 1,679,827 (1.53×) |
| `ckks_encode_encrypt_sym` | 2048 | 5,281,813 | 3,247,039 (1.63×) | **3,227,289 (1.64×)** | 3,258,351 (1.62×) |
| `ckks_encode_encrypt_sym` | 4096 | 41,622,025 | 28,352,875 (1.47×) | **28,175,881 (1.48×)** | 28,210,165 (1.48×) |
| sym, excl. sampling of `a` | 1024 | 1,307,487–1,307,488 | **371,121 (3.52×)** | 371,307 (3.52×) | 412,324 (3.17×) |
| sym, excl. sampling of `a` | 2048 | 2,792,280–2,792,281 | 757,506 (3.69×) | **737,756 (3.78×)** | 768,819 (3.63×) |
| sym, excl. sampling of `a` | 4096 | 17,819,986–17,819,989 | 4,550,836 (3.92×) | **4,373,842 (4.07×)** | 4,408,129 (4.04×) |
| `ckks_encode_encrypt_asym` | 1024 | 1,848,643 | 443,655 (4.17×) | **443,546 (4.17×)** | 504,888 (3.66×) |
| `ckks_encode_encrypt_asym` | 2048 | 3,963,360 | 910,261 (4.35×) | **879,860 (4.50×)** | 926,085 (4.28×) |
| `ckks_encode_encrypt_asym` | 4096 | 25,380,055 | 5,470,486 (4.64×) | **5,200,339 (4.88×)** | 5,249,557 (4.83×) |

### Per-step breakdown (N = 4096, final configuration)

Summed over the 3 primes. `(scalar)` marks steps that run the same scalar code in both versions.
**`ckks_encode_encrypt_sym`**

| Step | Scalar | LOW (LMUL=4, `kl_lazy`) | MEDIUM (LMUL=4, `kl_lazy`) | HIGH (LMUL=4, `kl_reuse`) |
|---|---:|---:|---:|---:|
| `sample_poly_uniform` | 23,802,039 | 23,802,039 (scalar) | 23,802,039 (scalar) | 23,802,036 (scalar) |
| `expand_poly_ternary` | 282,684 | 282,684 (scalar) | 282,684 (scalar) | 282,684 (scalar) |
| `ntt_roots_initialize` | 847,963 | 847,963 (scalar) | 847,963 (scalar) | 847,963 (scalar) |
| `ntt(s)` | 6,802,068 | 1,422,264 (4.78×) | 1,021,035 (6.66×) | 405,006 (16.79×) |
| `poly_mul_mod(a*s)` | 626,715 | 425,511 (1.47×) | 257,895 (2.43×) | 51,879 (12.08×) |
| `poly_neg_mod` | 208,920 | 87,573 (2.39×) | 67,989 (3.07×) | 27,951 (7.47×) |
| `reduce_set_pte` | 1,923,123 | 1,923,123 (scalar) | 1,923,123 (scalar) | 1,923,126 (scalar) |
| `ntt(m+e)` | 6,796,536 | 1,422,264 (4.78×) | 1,021,035 (6.66×) | 405,006 (16.78×) |
| `poly_add_mod` | 270,369 | 109,080 (2.48×) | 82,584 (3.27×) | 40,821 (7.23×) |

**`ckks_encode_encrypt_asym`**

| Step | Scalar | LOW (LMUL=4, `kl_lazy`) | MEDIUM (LMUL=4, `kl_lazy`) | HIGH (LMUL=4, `kl_reuse`) |
|---|---:|---:|---:|---:|
| `expand_poly_ternary(u)` | 282,687 | 282,684 (scalar) | 282,684 (scalar) | 282,687 (scalar) |
| `ntt_roots_initialize` | 847,963 | 847,963 (scalar) | 847,963 (scalar) | 847,963 (scalar) |
| `ntt(u)` | 6,802,068 | 1,422,261 (4.78×) | 1,021,032 (6.66×) | 405,006 (16.79×) |
| `poly_mul_mod(pk1*u)` | 602,142 | 426,276 (1.41×) | 258,084 (2.33×) | 51,924 (11.60×) |
| `poly_mul_mod(pk0*u)` | 602,142 | 426,276 (1.41×) | 258,084 (2.33×) | 51,924 (11.60×) |
| `reduce_set_e_small` | 147,489 | 147,486 (scalar) | 147,486 (scalar) | 147,489 (scalar) |
| `ntt(e1)` | 6,798,168 | 1,422,261 (4.78×) | 1,021,032 (6.66×) | 405,006 (16.79×) |
| `poly_add_mod(c1)` | 270,372 | 109,845 (2.46×) | 82,773 (3.27×) | 40,872 (7.22×) |
| `reduce_set_pte` | 1,935,411 | 1,935,411 (scalar) | 1,935,411 (scalar) | 1,935,414 (scalar) |
| `ntt(m+e0)` | 6,796,536 | 1,422,261 (4.78×) | 1,021,032 (6.66×) | 405,006 (16.78×) |
| `poly_add_mod(c0)` | 270,372 | 109,845 (2.46×) | 82,773 (3.27×) | 40,872 (7.22×) |

### One-time setup and encoding

The vector `ntt` needs a Shoup table (one value per twiddle factor) for each prime. Like the NTT roots, it depends only on the prime, so it is computed once and is **not** included in the encryption totals above. With the final configuration it costs, summed over all primes:

| N | LOW (LMUL=4) | MEDIUM (LMUL=4) | HIGH (LMUL=4) |
|---:|---:|---:|---:|
| 1024 | 15,948 | 10,044 | 2,704 |
| 2048 | 31,884 | 20,076 | 5,396 |
| 4096 | 191,268 | 120,420 | 32,340 |

i.e. 0.7 % (HIGH) to 2.2 % (LOW) of the asymmetric encryption at N = 4096. The tables below are from the LMUL study.

#### LOW (VLEN=128)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 1024 | 151,585–153,634 | 39,179 (3.92×) | 23,179 (6.63×) | **15,883 (9.54×)** |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 2048 | 303,138–307,233 | 78,347 (3.92×) | 46,347 (6.63×) | **31,755 (9.55×)** |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 4096 | 606,238–614,429 | 156,683 (3.92×) | 92,683 (6.63×) | **63,499 (9.55×)** |
| `ntt_shoup_table` (setup, all primes) | 1024 | – | 38,924 | 23,052 | **15,884** |
| `ntt_shoup_table` (setup, all primes) | 2048 | – | 77,836 | 46,092 | **31,756** |
| `ntt_shoup_table` (setup, all primes) | 4096 | – | 466,980 | 276,516 | **190,500** |

#### MEDIUM (VLEN=512)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 1024 | 151,585–153,634 | 15,947 (9.63×) | 11,627 (13.21×) | **10,027 (15.12×)** |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 2048 | 303,138–307,233 | 31,883 (9.64×) | 23,243 (13.22×) | **20,043 (15.12×)** |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 4096 | 606,238–614,429 | 63,755 (9.64×) | 46,475 (13.22×) | **40,075 (15.13×)** |
| `ntt_shoup_table` (setup, all primes) | 1024 | – | 15,884 | 11,596 | **10,028** |
| `ntt_shoup_table` (setup, all primes) | 2048 | – | 31,756 | 23,180 | **20,044** |
| `ntt_shoup_table` (setup, all primes) | 4096 | – | 190,500 | 139,044 | **120,228** |

#### HIGH (VLEN=2048)

| Function | N | Scalar (cycles) | LMUL=1 | LMUL=2 | LMUL=4 |
|---|---:|---:|---:|---:|---:|
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 1024 | 151,585–153,634 | 4,155 (36.98×) | 3,187 (48.21×) | **2,699 (56.16×)** |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 2048 | 303,138–307,233 | 8,299 (37.02×) | 6,363 (48.28×) | **5,387 (56.27×)** |
| `ntt_shoup_table` (kernel, vs. 64-bit division) | 4096 | 606,238–614,429 | 16,587 (37.04×) | 12,715 (48.32×) | **10,763 (56.33×)** |
| `ntt_shoup_table` (setup, all primes) | 1024 | – | 4,140 | 3,180 | **2,700** |
| `ntt_shoup_table` (setup, all primes) | 2048 | – | 8,268 | 6,348 | **5,388** |
| `ntt_shoup_table` (setup, all primes) | 4096 | – | 49,572 | 38,052 | **32,292** |

Encoding (`ckks_encode_base`, double-precision complex IFFT in software, no FPU) is scalar code and costs the same on every configuration: **18,813,975** cycles (N = 1024), **39,492,519** (N = 2048), **82,691,185** (N = 4096). At N = 4096 it is about twice the whole scalar symmetric encryption. Its steps (IFFT) and the share of encoding, sampling and encryption in one message are in the [scalar profile](../applications/seal-embedded/scalar_profiling.md).

## Best LMUL per Configuration

**Final recommendation (optimized NTT): LOW → LMUL = 4, MEDIUM → LMUL = 4, HIGH → LMUL = 4 for N ≥ 2048 and LMUL = 2 for N = 1024.**

With the final NTT, HIGH was measured at LMUL = 2 and 4 (LOW and MEDIUM at their LMUL-study optimum, 4):

| HIGH, final NTT | N = 1024 | N = 2048 | N = 4096 |
|---|---|---|---|
| `ntt` (vs one-shot) | **34,433 (13.87×, LMUL=2)** / 38,435 (12.42×, LMUL=4) | **72,885 (14.32×, LMUL=2)** / 73,427 (14.22×, LMUL=4) | 141,068 (16.06×, LMUL=2) / **135,002 (16.78×, LMUL=4)** |
| `ckks_encode_encrypt_sym` | **1,602,508 (1.61×, LMUL=2)** / 1,609,048 (1.60×, LMUL=4) | 3,167,428 (1.67×, LMUL=2) / **3,165,584 (1.67×, LMUL=4)** | 27,840,610 (1.50×, LMUL=2) / **27,786,646 (1.50×, LMUL=4)** |
| `ckks_encode_encrypt_asym` | **389,097 (4.75×, LMUL=2)** / 398,723 (4.64×, LMUL=4) | 790,074 (5.02×, LMUL=2) / **786,940 (5.04×, LMUL=4)** | 4,697,449 (5.40×, LMUL=2) / **4,614,295 (5.50×, LMUL=4)** |

Keeping the twiddles in registers removed the scalar pattern loop that made `kl_v1` prefer LMUL = 2 on HIGH; at N = 1024 each NTT stage has only 512 butterflies, i.e. 2 strips at LMUL = 4, so LMUL = 2 still wins there.

### LMUL study with the first NTT version (`kl_v1`)

Best LMUL (fewest vector cycles) for each function; one value means the same LMUL is best for all three N.

| Function | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
| --- | --- | --- | --- |
| `poly_add_mod`, `poly_neg_mod`, `poly_mul_mod` | 4 | 4 | 4 |
| `ntt` (constant geometry) | 4 | 4 | 1 (N=1024), 2 (N=2048, 4096) |
| `ntt_ct` (Cooley-Tukey) | 2 | 1 | 1 |
| `ckks_encode_encrypt_sym` | 4 | 4 | 1 (N=1024), 2 (N=2048, 4096) |
| `ckks_encode_encrypt_asym` | 4 | 4 | 2 |

With `kl_v1`: LOW → LMUL = 4, MEDIUM → LMUL = 4, HIGH → LMUL = 2.

- **LOW and MEDIUM:** LMUL = 4 is best for every kernel used by the encryption and for both encryption functions, at every N. The gain is large on LOW (asym, N = 4096: 18.8 M cycles at LMUL = 1, 12.4 M at LMUL = 2, 9.6 M at LMUL = 4), smaller on MEDIUM (10.0 M / 8.2 M / 7.8 M).
- **HIGH:** the element-wise kernels are still fastest at LMUL = 4, but the `ntt`, which dominates the vector part of the encryption, is fastest at LMUL = 2 (N ≥ 2048). The whole encryption is therefore best at LMUL = 2, but only by 0.1–0.9 % over LMUL = 4 (asym, N = 4096: 5.20 M vs 5.25 M cycles). Using a different LMUL per kernel (LMUL = 2 for the NTT, 4 for the element-wise kernels) would save less than 1 % more.

## Analysis

- **Speedup grows with the configuration, and with N for the NTT.** At N = 4096 the final `ntt` reaches 4.8× (LOW), 6.7× (MEDIUM) and 16.8× (HIGH) over the library's default (one-shot) NTT; `poly_mul_mod` 1.4× / 2.3× / 11.6×, following the multiplier width (32 / 128 / 1024 bit).
- **Two scalar baselines for the NTT.** On CV32E40X the library's fast mode is 2.4× faster than its default one-shot mode (about 38 vs 92 cycles per butterfly), because it already uses Shoup/Harvey multiplication and lazy reduction with precomputed tables. Against the fast mode, the vector NTT reaches 1.96× (LOW), 2.73× (MEDIUM) and 6.78× (HIGH) at N = 4096: this is the gain of vectorization alone.
- **The NTT is memory-bound on HIGH and compute-bound on LOW/MEDIUM.** Vicuna moves one 32-bit word per cycle. `kl_v1` moves 6 words per butterfly (U, V, W, W′, R1, R2), a floor of 6 cycles; `kl_reuse` about 4. HIGH reaches 5.5 cycles per butterfly with `kl_reuse` (8.1 with `kl_v1`). LOW (19.3) and MEDIUM (13.8, with `kl_lazy`) are limited by their 32-bit ALU, which is why lazy reduction (fewer instructions) helps them and twiddle reuse (less memory traffic) helps HIGH.
- **Memory-bound kernels.** Vicuna's memory interface moves one 32-bit element per cycle in every configuration. `poly_add_mod` needs 3 loads/stores per element, i.e. at least 12,288 cycles at N = 4096; HIGH takes 13,608, within 11 % of that limit. LOW and MEDIUM stay further away because their 32-bit ALU pipelines, not memory, limit them.
- **Amdahl's law limits the whole encryption.** Symmetric encryption spends 23.8 M of its 41.6 M scalar cycles (N = 4096) in `sample_poly_uniform` (SHAKE-256), which stays scalar: the speedup is 1.37× / 1.42× / 1.50×, but 2.73× / 3.24× / 4.47× without that step. Even then, on HIGH about 77 % of the remaining time is scalar code (`reduce_set_pte` 1.92 M, `ntt_roots_initialize` 0.85 M, `expand_poly_ternary` 0.28 M cycles). Asymmetric encryption has no uniform sampling and reaches 2.97× / 3.65× / 5.50×. This is also why the optimized NTT (11–43 % fewer NTT cycles) shortens the asymmetric encryption by only 6–21 % and the symmetric one by 1–4 %.
- **Encoding dominates the full flow.** Encoding a message (82.7 M cycles at N = 4096) costs more than encrypting it, in every configuration; Vicuna has no floating point.
- **Larger LMUL amortises a fixed per-instruction cost.** Each vector instruction is issued by the host, offloaded over X-IF and has a start-up latency in Vicuna, independent of the number of elements. With few elements per instruction (LOW, LMUL = 1: 4 elements) this cost dominates: all three element-wise kernels are then slower than scalar code (0.63–0.98×). LMUL = 4 spreads it over 4× more elements.
- **Why `kl_v1` preferred LMUL = 2 on HIGH.** With 256 elements per instruction (LMUL = 4), more NTT stages are shorter than one vector, and for those `kl_v1` rebuilds a periodic twiddle pattern of VLMAX elements in a scalar loop (estimated ~18 k cycles per NTT at LMUL = 4). `kl_reuse` builds the pattern in registers instead and is fastest at LMUL = 4 for N ≥ 2048.
- **Cooley-Tukey vs constant geometry.** The vectorized Cooley-Tukey NTT is never faster than the scalar one (0.30–1.00×; at best LMUL 0.71–1.00×): in the last stages each group has only 1–4 elements, so a full sequence of ~34 vector instructions processes 1–2 butterflies. Larger LMUL makes it worse, which indicates that Vicuna's instruction latency depends on the register-group size, not on the number of active elements. The constant-geometry NTT processes all n/2 butterflies of every stage as full vectors and, at N = 4096, is 4.8–16.8× faster than the one-shot scalar NTT (1.96–6.78× than the fast one).
- **No masked instructions.** With `VREG_W = 128` (LOW) and LMUL > 1, Vicuna writes comparison results to the wrong mask byte: in `hw/vendor/TU_Wien_vicuna/rtl/vproc_vregpack.sv` the byte index `mul_idx*(VPORT_W/256)` is 0 for `VPORT_W = 128`, so all registers of a group write byte 0. The kernels therefore use mask-free equivalents based on unsigned minimum (e.g. `x mod q = min(x, x − q)` for x < 2q). This costs about +15–24 % in `poly_mul_mod` (two extra instructions per carry) and saves about 2–7 % in the other kernels; on the whole encryption the net effect is within ±2 %.
- **Scalar time depends on code placement.** The same scalar function takes slightly different times in different firmware builds (e.g. `poly_add_mod`, N = 4096: 90,123 cycles in the LMUL = 4 build, 98,315 in the LMUL = 1 and 2 builds), because changing the vector code moves the scalar code in memory and the CV32E40X fetch timing depends on alignment. The time does not depend on the Vicuna configuration. Speedups are therefore always taken against the scalar time of the same build, and the best LMUL is chosen by comparing vector cycles directly.

## Related Documents

- [SEAL-embedded architecture](../applications/seal-embedded/architecture.md)
- [X-HEEP integration](../applications/seal-embedded/xheep_integration.md)
- [SEAL_embedded_rvv benchmark](../../sw/applications/SEAL_embedded_rvv/README.md)
- [FPGA synthesis](implementation/fpga/fpga_synthesis.md)
- [FPGA implementation results](implementation/fpga/fpga_REPORT.md)
- [ASIC implementation results](implementation/asic/asic_REPORT.md)
