# SEAL-embedded — Scalar Profile (cve2)

Where the time goes when one message is encoded and encrypted on the scalar cve2 (CV32E20) core alone (configuration CVE2: `CPU=cv32e20`, `RV32VX=0`). All code is scalar (RV32IMC), and cve2 has no FPU, so the double-precision encoding runs in soft-float.

> **Values.** The tables keep the structure of the previous profile; their values will be filled in once the library is profiled on cve2.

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

_Charts (pie charts per N and setting, `se_profile_n<N>_<version>.svg` from `seal_embedded_profile.sh`): to be added after profiling on cve2._

Share of one message's cycles :

| Flow | Setting | N | Total | Encoding | of which IFFT | Sampling | Encryption | of which NTT | NTT / encryption | Speed-up if NTT took 0 |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| sym | default | 1024 | | | | | | | | |
| sym | default | 2048 | | | | | | | | |
| sym | default | 4096 | | | | | | | | |
| asym | default | 1024 | | | | | | | | |
| asym | default | 2048 | | | | | | | | |
| asym | default | 4096 | | | | | | | | |
| sym | fast | 1024 | | | | | | | | |
| sym | fast | 2048 | | | | | | | | |
| sym | fast | 4096 | | | | | | | | |
| asym | fast | 1024 | | | | | | | | |
| asym | fast | 2048 | | | | | | | | |
| asym | fast | 4096 | | | | | | | | |

N = 4096 uses 3 primes, N = 1024 and 2048 one.

The NTT column sums every forward NTT of every prime: symmetric `ntt(s)` and `ntt(m+e)`, asymmetric `ntt(u)`, `ntt(e1)` and `ntt(m+e0)`. It is a share of the whole message. The "NTT / encryption" column is the NTT's share of the encryption step alone. Even an NTT that took no time would speed up the whole message by at most the factor in the last column, because encoding and sampling stay.

### Encoding steps (cycles)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| `place_values` | | | |
| IFFT, default (roots on the fly) | | | |
| IFFT roots, copy of the table (fast) | | | |
| IFFT, fast (roots loaded) | | | |
| `scale_round` | | | |
| **`ckks_encode_base`, default** | | | |
| **`ckks_encode_base`, fast** | | | |

### Sampling steps (cycles)

| Step | N = 1024 | N = 2048 | N = 4096 |
|---|---:|---:|---:|
| `ckks_sym_init` (e, CBD) | | | |
| `sample_poly_uniform` (a, all primes. Done inside the symmetric encryption) | | | |
| `ckks_asym_init` | | | |
| — u (ternary) | | | |
| — e0 (CBD), added to the plaintext | | | |
| — e1 (CBD) | | | |

## Observations

_To be written after profiling on cve2._

## Method notes

- Tables are copied from a buffer that stands for flash, and the copy is timed. The IFFT table at N = 1024 and 4096 is the adapter's (`params/n<N>/ifft_roots_<N>.dat`).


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
