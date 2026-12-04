# SEAL-embedded — Scalar Profile (CV32E40X only)

Where the time goes when one message is encoded and encrypted on the host core alone. All code is scalar (RV32IM), and the CV32E40X has no FPU, so the double-precision encoding runs in soft-float.

## Setup
Run on x-heep, cycles measured with `mcycle` CSR, `-O2`, GCC 13.2. Cycle counts are exact: there are no caches.

Two library settings (`user_defines.h`) are compared:

| Setting | `SE_IFFT_TYPE` | `SE_NTT_TYPE` | `SE_INDEX_MAP_TYPE` | `SE_DATA_LOAD_TYPE` | Extra memory per prime |
|---|---|---|---|---|---|
| **default** (the build used in this repository) | 0: IFFT roots computed on the fly (`sin`/`cos`) | 1: roots computed once per prime ("one-shot"), Barrett butterflies | 1: computed once, kept | – | NTT roots 4N B RAM |
| **fast** (the library's speed-optimised options) | 1: IFFT roots loaded (16N B) | 3: roots + Shoup quotients loaded (8N B), lazy Harvey butterflies | 1 | 1: copied from headers (no file I/O on X-HEEP) | IFFT table 16N B + NTT table 8N B, in RAM and in flash |

## What one message costs

`se_encrypt_seeded()` runs three phases per message:

1. **Encoding**: `ckks_encode_base()`: takes in input a vector of N/2 floating point elements (the sampled data from sensors) and apply permutation through the index map, IFFT (complex doubles), scaling and rounding to integers. Return an integer vector of N elements.
2. **Sampling**: `ckks_sym_init()` / `ckks_asym_init()`: SHAKE-256 PRNG draws of the error `e` (symmetric), or `u`, `e0`, `e1` (asymmetric). Done once, before the loop over the primes.
3. **Encryption**: `ckks_encode_encrypt_sym/asym()` for every prime. The symmetric version also samples the uniform polynomial `a` for every prime. In the charts this is counted as **sampling**, not encryption.

Not included: one-time setup (`ckks_setup`, secret key), the public-key copy of the asymmetric version (2 × 4N B per prime), `ckks_next_prime_*` (negligible with `small_s`/`small_u`).

## Results

![N = 4096, default setting](figures/scalar_profile_n4096_default.svg)

![N = 4096, fast setting](figures/scalar_profile_n4096_fast.svg)

Charts for every N and setting are in [figures/](figures/).

Share of one message's cycles :

| Flow | Setting | N | Total | Encoding | of which IFFT | Sampling | Encryption | of which NTT | NTT / encryption | Speed-up if NTT took 0 |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| sym | default | 1024 | 24.5 M | 76.9 % | 75.0 % | 17.8 % | 5.3 % | 3.9 % | 74 % | 1.04× |
| sym | default | 2048 | 50.9 M | 77.6 % | 75.7 % | 17.0 % | 5.5 % | 4.1 % | 75 % | 1.04× |
| sym | default | 4096 | 136.6 M | 60.5 % | 59.2 % | 26.4 % | 13.0 % | 10.0 % | 77 % | 1.11× |
| asym | default | 1024 | 27.4 M | 68.7 % | 67.0 % | 24.5 % | 6.8 % | 5.2 % | 76 % | 1.05× |
| asym | default | 2048 | 56.8 M | 69.5 % | 67.9 % | 23.5 % | 7.0 % | 5.5 % | 79 % | 1.06× |
| asym | default | 4096 | 134.8 M | 61.3 % | 60.0 % | 19.8 % | 18.8 % | 15.1 % | 80 % | 1.18× |
| sym | fast | 1024 | 14.3 M | 64.3 % | 61.1 % | 30.4 % | 5.3 % | 2.8 % | 53 % | 1.03× |
| sym | fast | 2048 | 30.9 M | 67.0 % | 64.0 % | 27.9 % | 5.1 % | 2.8 % | 55 % | 1.03× |
| sym | fast | 4096 | 90.5 M | 49.2 % | 47.1 % | 39.9 % | 11.0 % | 6.2 % | 56 % | 1.07× |
| asym | fast | 1024 | 16.9 M | 54.4 % | 51.6 % | 39.6 % | 6.0 % | 3.5 % | 58 % | 1.04× |
| asym | fast | 2048 | 36.2 M | 57.2 % | 54.6 % | 36.9 % | 5.9 % | 3.6 % | 61 % | 1.04× |
| asym | fast | 4096 | 84.7 M | 52.5 % | 50.3 % | 31.5 % | 15.9 % | 9.9 % | 62 % | 1.11× |

N = 4096 uses 3 primes, N = 1024 and 2048 one, hence the jump of the encryption share at 4096.

The NTT column sums every forward NTT of every prime: symmetric `ntt(s)` and `ntt(m+e)`, asymmetric `ntt(u)`, `ntt(e1)` and `ntt(m+e0)`. It is a share of the whole message. Within the encryption step alone the NTT is the largest part (the "NTT / encryption" column, 74–80 % in the default setting). Still, even an NTT that took no time would speed up the whole message by at most the factor in the last column, because encoding and sampling stay.

### Encoding steps (cycles)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| `place_values` | 77,231 | 154,422 | 309,775 |
| IFFT, default (roots on the fly) | 18,349,819 | 38,566,006 ¹ | 80,827,051 ¹ |
| IFFT roots, copy of the table (fast) | 163,848 | 327,687 | 655,367 |
| IFFT, fast (roots loaded) | 8,588,139 | 19,465,864 ² | 41,995,679 |
| `scale_round` | 385,355 | 772,091 | 1,554,359 |
| **`ckks_encode_base`, default** | **18,813,975** | **39,492,519** | **82,691,185** |
| **`ckks_encode_base`, fast** | **9,214,573** | **20,720,064** | **44,515,180** |

¹ `ckks_encode_base` total minus the other two steps

² With a root table built on the device.

### Sampling steps (cycles)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| `ckks_sym_init` (e, CBD) | 3,083,949 | 6,145,644 | 12,290,412 |
| `sample_poly_uniform` (a, all primes. Done inside the symmetric encryption) | 1,267,503 | 2,489,532 | 23,802,036 |
| `ckks_asym_init` | **6,713,424** | **13,382,159** | **26,717,389** |
| — u (ternary) | 561,127 | 1,116,837 | 2,187,235 |
| — e0 (CBD), added to the plaintext | 3,083,116 | 6,144,811 | 12,289,579 |
| — e1 (CBD) | 3,068,779 | 6,120,108 | 12,240,172 |

## Observations

- **Encoding dominates**: 49–78 % of the flow, almost all of it the IFFT. Without an FPU every complex butterfly is a sequence of soft-float calls. It is about 1,700 cycles per butterfly with loaded roots.
- **Half of the default IFFT is computing its roots.** On the fly, each of the N−1 roots costs a soft-float `sin` and `cos`, about 9,500 cycles. Loading the table instead halves the IFFT (1.9–2.1×). Even then the IFFT remains the largest part (47–64 %).
- **Sampling is second** (17–40 %). Each 96-byte PRNG draw is one SHAKE-256 (Keccak) permutation, about 48,000 cycles, i.e. about 3,000 cycles per CBD coefficient. At N = 4096 the symmetric flow samples more than the asymmetric one because `a` is drawn again for every prime.
- **The encryption arithmetic is a small part of the flow**: 5–19 % of the whole function.
- **Loading tables is not free.** The library copies them with `memcpy`, about 10 cycles per byte here. X-HEEP's `memcpy` (`sw/device/lib/base/memory.c`) copies one byte per loop iteration: `lb`, `sb`, three `addi` and a taken `bnez`, plus a load-use stall. A word copy would take about 2.5 cycles per byte. Copying the fast NTT table of one prime (32 KB at N = 4096, 327,684 cycles) costs more than computing the one-shot roots (282,654 cycles). The fast setting gains on the NTT only through its butterflies (2.4× faster).

## Method notes

- Tables are copied from a buffer that stands for flash, and the copy is timed. The IFFT table at N = 1024 and 4096 is the adapter's (`params/n<N>/ifft_roots_<N>.dat`).


## Reproduce

The numbers above were combined from several earlier runs, and the fast-setting encryption is an estimate. `scripts/seal_benchmark/seal_embedded_profile.sh` now measures everything of one (N, version) in one run, with the library really built in the fast setting (tables from `sw/SEAL_embedded/params/n<N>`):

```bash
scripts/seal_benchmark/seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"
# -> scripts/seal_benchmark/output/se_profile_n<N>_<version>.md / .svg
```

See [Seal_embedded_readme.md](../../../Seal_embedded_readme.md).

## Related Documents

- [SEAL-embedded architecture](architecture.md)
- [X-HEEP integration](xheep_integration.md)
- [RVV profiling](../../vector%20coprocessors/rvv_profiling.md)
