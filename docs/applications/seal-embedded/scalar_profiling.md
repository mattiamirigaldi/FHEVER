# SEAL-embedded — Scalar Profile (cve2)

Where the time goes when one message is encoded and encrypted on the scalar cve2 (CV32E20) core (configuration CVE2: `CPU=cv32e20`, `RV32VX=0`). All code is scalar (RV32IMC), and cve2 has no FPU, so the double-precision encoding runs in soft-float.

## Setup
Run on X-HEEP in Verilator (CVE2 configuration: ANT-V with `RV32VX=0`, `MEMORY_BANKS=16`), cycles measured with the `mcycle` CSR, `-O2`, GCC 13.2. Cycle counts are exact: there are no caches, so each value is a single run. 

Two SEAL-embedded library settings (`user_defines.h`) are compared:

| Setting | `SE_IFFT_TYPE` | `SE_NTT_TYPE` | `SE_INDEX_MAP_TYPE` | `SE_DATA_LOAD_TYPE` | Extra memory per prime |
|---|---|---|---|---|---|
| **default** | 0: IFFT roots computed on the fly (`sin`/`cos`) | 1: roots computed once per prime ("one-shot"). Used Barrett reduction | 1: computed once, kept | – | NTT roots, 4N B in RAM |
| **fast** | 1: IFFT roots loaded (16N B) | 3: roots + Shoup quotients loaded (8N B). Used lazy Harvey butterflies | 1 | 1: copied from headers (no file I/O on X-HEEP) | IFFT table 16N B + NTT table 8N B, in RAM and in flash |

## What one message costs

`se_encrypt_seeded()` runs three phases per message:

1. **Encoding**: `ckks_encode_base()`: takes in input a vector of N/2 floating point elements (the sampled data from sensors) and apply permutation through the index map, IFFT (complex doubles), scaling and rounding to integers. Return an integer vector of N elements.
2. **Sampling**: `ckks_sym_init()` / `ckks_asym_init()`: SHAKE-256 PRNG draws of the error `e` (symmetric), or `u`, `e0`, `e1` (asymmetric). Done once, before the loop over the primes.
3. **Encryption**: `ckks_encode_encrypt_sym/asym()` for every prime. The symmetric version also samples the uniform polynomial `a` for every prime. In the charts this is counted as **sampling**, not encryption.

Not included: one-time setup (`ckks_setup`, secret key), the public-key copy of the asymmetric version (2 × 4N B per prime), `ckks_next_prime_*` (negligible with `small_s`/`small_u`).

Profiled SEAL embedded with all configuable polynome degreee N (1024, 2048, 4096).

## Results

![N = 4096, default setting](figures/scalar_profile_n4096_default.svg)

![N = 4096, fast setting](figures/scalar_profile_n4096_fast.svg)

Charts for every N and setting are in [figures/](figures/).

Share of one message's cycles:

| Flow | Setting | N | Total | Encoding | of which IFFT | Sampling | Encryption | of which NTT | NTT / encryption |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| sym | default | 1024 | 26.62 M | 75.3 % | 73.5 % | 19.4 % | 5.3 % | 3.6 % | 69.1 % |
| sym | default | 2048 | 55.32 M | 76.0 % | 74.2 % | 18.6 % | 5.4 % | 3.8 % | 71.0 % |
| sym | default | 4096 | 150.00 M | 58.7 % | 57.4 % | 28.7 % | 12.6 % | 9.2 % | 72.6 % |
| asym | default | 1024 | 29.99 M | 66.8 % | 65.2 % | 26.6 % | 6.6 % | 4.9 % | 74.4 % |
| asym | default | 2048 | 62.22 M | 67.6 % | 66.0 % | 25.7 % | 6.8 % | 5.1 % | 76.0 % |
| asym | default | 4096 | 146.73 M | 60.0 % | 58.7 % | 21.7 % | 18.3 % | 14.2 % | 77.5 % |
| sym | fast | 1024 | 15.84 M | 61.6 % | 57.2 % | 32.7 % | 5.7 % | 2.8 % | 49.0 % |
| sym | fast | 2048 | 33.63 M | 63.7 % | 59.6 % | 30.6 % | 5.6 % | 2.9 % | 51.2 % |
| sym | fast | 4096 | 101.69 M | 46.0 % | 43.3 % | 42.3 % | 11.7 % | 6.2 % | 53.1 % |
| asym | fast | 1024 | 18.94 M | 51.5 % | 47.9 % | 42.1 % | 6.4 % | 3.5 % | 55.6 % |
| asym | fast | 2048 | 39.92 M | 53.7 % | 50.2 % | 40.0 % | 6.3 % | 3.6 % | 57.7 % |
| asym | fast | 4096 | 94.07 M | 49.7 % | 46.8 % | 33.9 % | 16.4 % | 9.6 % | 58.6 % |

N = 4096 uses 3 primes, N = 1024 and 2048 one, hence the jump of the encryption share at 4096.

The NTT column sums every forward NTT of every prime: symmetric `ntt(s)` and `ntt(m+e)`, asymmetric `ntt(u)`, `ntt(e1)` and `ntt(m+e0)`. 

### Encoding steps (cycles)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| `place_values` | 86,967 | 173,887 ¹ | 347,727 |
| IFFT, default (roots on the fly) | 19,552,375 | 41,070,997 | 86,055,524 |
| IFFT roots, copy of the table (fast) | 196,621 | 393,229 | 786,445 |
| IFFT, fast (roots loaded) | 9,066,660 | 20,044,302 | 44,024,304 |
| `scale_round` | 401,920 | 805,039 ¹ | 1,607,811 ¹ |
| **`ckks_encode_base`, default** | **20,041,262** | **42,049,923** | **88,011,062** |
| **`ckks_encode_base`, fast** | **9,752,168** | **21,430,285** | **46,770,944** |

¹ Default build. In the fast build: `place_values` 176,959 at N = 2048; `scale_round` 815,795 at N = 2048 and 1,612,468 at N = 4096.

### Sampling steps (cycles)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| `ckks_sym_init` (e, CBD) | 3,662,596 | 7,324,036 | 14,646,916 |
| `sample_poly_uniform` (a, all primes. Done inside the symmetric encryption) | 1,508,862 | 2,963,354 | 28,378,302 |
| `ckks_asym_init` | **7,980,543** | **15,960,389** | **31,864,580** |
| — u (ternary) | 663,874 | 1,327,688 | 2,599,815 |
| — e0 (CBD), added to the plaintext | 3,665,780 | 7,331,508 | 14,662,964 |
| — e1 (CBD) | 3,650,356 | 7,300,660 | 14,601,268 |

Default build. The fast build differs by less than 0.2 %.

### Encryption steps (cycles, summed over the primes)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| **`ckks_encode_encrypt_sym`, default** | **2,911,753** | **5,946,301** | **47,341,669** |
| **`ckks_encode_encrypt_sym`, fast** | **2,420,851** | **4,866,580** | **40,262,644** |
| — of which `sample_poly_uniform` (a) | 1,508,862 | 2,963,354 | 28,378,302 |
| **`ckks_encode_encrypt_asym`, default** | **1,971,276** | **4,208,538** | **26,850,736** |
| **`ckks_encode_encrypt_asym`, fast** | **1,202,938** | **2,525,004** | **15,444,726** |
| one forward NTT (`ntt(s)`), default (Barrett) | 485,271 | 1,059,194 | 6,888,309 |
| one forward NTT (`ntt(s)`), fast (Shoup, lazy) | 222,923 | 485,628 | 3,152,647 |
| NTT roots, default (computed, `ntt_roots_initialize`) | 65,583 | 131,119 | 786,586 |
| NTT roots, fast (copy of the table) | 98,333 | 196,637 | 1,179,744 |

The other steps (`poly_mul_mod`, `reduce_set_pte`, ...) are in the per-run summaries `se_profile_n<N>_<version>.md`. In every run the sum of the timed steps matches the library call (the `sym_total` and `asym_total` checks pass).

## Observations

- **Encoding dominates**: 46–76 % of the flow, almost all of it the IFFT. Without an FPU every complex butterfly is a sequence of soft-float calls. About 1,800 cycles per butterfly with loaded roots.
- **Half of the default IFFT is computing its roots.** On the fly, each of the N−1 roots costs a soft-float `sin` and `cos`, about 10,300 cycles. Loading the table instead halves the IFFT (1.95–2.16×). Even then the IFFT remains the largest part (43–60 %).
- **Sampling is second** (19–42 %).
- **The encryption arithmetic is a small part of the flow**: 5–18 % of the message, of which the NTT is 49–78 %.
- **Loading tables is not free.** The library copies them with `memcpy`, 12 cycles per byte here: X-HEEP's `memcpy` (`sw/device/lib/base/memory.c`) copies one byte per loop iteration. Copying the fast NTT table of one prime (32 KB at N = 4096, 393,248 cycles) costs more than computing the one-shot roots (262,195 cycles). The fast setting gains on the NTT only through its butterflies (2.2× faster).
- **cve2 vs. CV32E40X.** Another profile (commit `44c9990`) ran the same binaries on the CV32E40X. The cve2 core takes 9–12 % more cycles per message.

## Method notes

- Tables are copied from a buffer that stands for flash, and the copy is timed. The IFFT table at N = 1024 and 4096 is the adapter's (`params/n<N>/ifft_roots_<N>.dat`).
- Peak heap use goes from 44,620 B (N = 1024, default) to 202,852 B (N = 4096, fast), out of a 229,376 B heap.


## Reproduce

`scripts/seal_benchmark/seal_embedded_profile.sh` measures everything of one (N, version) in one run on the CVE2 configuration, with the library built in the chosen setting (fast-setting tables from `sw/SEAL_embedded/params/n<N>`):

```bash
scripts/seal_benchmark/seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"
# -> scripts/seal_benchmark/output/se_profile_n<N>_<version>.md / .svg
```

See [Seal_embedded_readme.md](../../../Seal_embedded_readme.md).

## Related Documents

- [SEAL-embedded architecture](architecture.md)
- [X-HEEP integration](xheep_integration.md)
- [RVV profiling](../../vector%20coprocessors/rvv_profiling.md)
