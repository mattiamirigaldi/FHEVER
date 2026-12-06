# Vector NTT variants

RVV implementations of SEAL-Embedded's negacyclic forward NTT (`ntt_inpl` in
`sw/SEAL_embedded/lib/ntt.c`). Tested with LMUL 1, 2, 4. 

The API and a one-line description of each variant are in
[`rvv_ntt.h`](rvv_ntt.h).

## Variants

| Variant | File | Algorithm | Multiply | Reduction | Twiddles | Extra RAM (besides the polynomial) |
|---|---|---|---|---|---|---|
| `ct` | `ntt_ct.c` | classic in-place Cooley-Tukey | Barrett | full | one scalar twiddle per group | roots = 4N B |
| `kl` | `ntt_kl.c` | constant geometry (Korn-Lambiotte) | Shoup | full | reloaded for every strip; periodic patterns built by a scalar loop | roots + Shoup table + ping-pong buffer = 12N B, + VLEN·LMUL/4 B static |
| `kl_reuse` | `ntt_kl_reuse.c` | constant geometry | Shoup | full | loaded / built once (vid, vand, vrgather) and kept in registers | 12N B |
| `kl_lazy` | `ntt_kl_lazy.c` | constant geometry | Shoup | lazy (values in [0, 4q). This mirrors the library's fast mode. | as `kl_reuse` | 12N B |


`ntt_common.c` holds what the KL variants share, the Shoup table
(`rvv_ntt_shoup_table`, computed once per prime) and a vector copy.

### Why these variants

The NTT `ct` has only a group of 1–2 butterflies in its last stage and this underutilization results in a computation slower than scalar code.

The KL butterfly reads U and V from the two halves of the array with unit
stride and writes R1, R2 interleaved (stride 8 B), so that at every stage the
vector register is full. 

- `kl` moves 6 words per butterfly (U, V, W, W′, R1, R2). With a memory
interface that moves one 32-bit word per cycle, 6 cycles per butterfly is a
hard floor.

- `kl_reuse` loads each twiddle vector once and keeps it in registers. For stages with m < VL it builds the periodic pattern `roots[m + (k mod m)]` in registers (`vle32` of m twiddles, then `vid`, `vand`, `vrgather`). For stages with m ≥ VL it reorders the loops so that all strips using the same twiddle slice run back to back. Traffic drops to about 4 words per butterfly. This targets memory-bound configurations.
- `kl_lazy` adds lazy reduction: 9 instead of 12 arithmetic instructions per butterfly. This targets configurations whose ALU, not memory, is the bottleneck. It requires q < 2³⁰ (true for all primes used).

##  Testing

The NTT variant to use in the encryption  (`rvv_ckks_*.c`, sym/asym benchmarks) can be  set with `-DRVV_NTT=RVV_NTT_KL | RVV_NTT_KL_REUSE | RVV_NTT_KL_LAZY`.

The default is set in `rvv_ntt.h`.

**Comparing the variants**: firmware selection `BENCH_SEL_NTT_VARIANTS` (or a
  single variant, `BENCH_SEL_NTTV_*` in `../../bench_config.h`). Each variant is
  timed against the library's fast scalar NTT (`ref_ntt_fast_inpl`,
  `../../scalar_ref.c`) and reported in the row group `ntt`:

  ```bash
  for c in LOW MEDIUM HIGH; do
      scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config $c --lmul "1 2 4" \
          --benches ntt_variants --results seal_bench_results/ntt_variants_$c &
  done; wait
  ```

  The report also contains the "NTT memory" table (RAM per variant from the
  firmware, code size from the ELF).

## Results

_Values to be filled in after benchmarking ANT-V._

Each variant against the library's two scalar NTTs on the same core: **balanced**
(the default, roots computed once per prime) and **fast** (precomputed roots,
lazy Harvey butterflies). One call, first prime. Each cell reports the best of
LMUL = 1, 2, 4. The last number in each cell is cycles per butterfly. 

**N = 1024** (5,120 butterflies). Cells: vector cycles (speedup over the balanced / fast scalar NTT, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | | | |
| `kl_reuse` | | | |
| `kl_lazy` | | | |
| `ct` | | | |
| scalar balanced (library default) | | | |
| scalar fast | | | |

**N = 2048** (11,264 butterflies). Cells: vector cycles (speedup over the balanced / fast scalar NTT, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | | | |
| `kl_reuse` | | | |
| `kl_lazy` | | | |
| `ct` | | | |
| scalar balanced (library default) | | | |
| scalar fast | | | |

**N = 4096** (24,576 butterflies). Cells: vector cycles (speedup over the balanced / fast scalar NTT, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | | | |
| `kl_reuse` | | | |
| `kl_lazy` | | | |
| `ct` | | | |
| scalar balanced (library default) | | | |
| scalar fast | | | |

At N = 4096 the optimizations give, against `kl_v1`:

| | LOW | MEDIUM | HIGH |
|---|---:|---:|---:|
| `kl_reuse` (twiddles in registers) | | | |
| `kl_lazy` (+ lazy reduction) | | | |
| best speedup over the balanced scalar NTT | | | |
| best speedup over the fast scalar NTT | | | |

_Analysis: to be written after benchmarking ANT-V._

**Used by the encryption:** _to be chosen per configuration after benchmarking ANT-V._
The default in `rvv_ntt.h` is `kl_lazy`.
The effect on the whole encryption is in `docs/vector coprocessors/rvv_profiling.md`.

