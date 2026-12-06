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

- `kl` moves 6 words per butterfly (U, V, W, W′, R1, R2). Vicuna's memory
interface moves one 32-bit word per cycle, so 6 cycles per butterfly is a hard
floor, about 6.3× the library's fast scalar NTT (37.8 cycles per butterfly).

- `kl_reuse` loads each twiddle vector once and keeps it in registers. For stages with m < VL it builds the periodic pattern `roots[m + (k mod m)]` in registers (`vle32` of m twiddles, then `vid`, `vand`, `vrgather`). For stages with m ≥ VL it reorders the loops so that all strips using the same twiddle slice run back to back. Traffic drops to about 4 words per butterfly (floor about 9.4× over fast scalar). This targets the memory-bound configuration (HIGH). 
- `kl_lazy` adds lazy reduction: 9 instead of 12 arithmetic instructions per butterfly. This targets the configurations whose 32-bit ALU is the bottleneck (LOW, MEDIUM). It requires q < 2³⁰ (true for all primes used).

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

Each variant against the library's two scalar NTTs on the same core: **balanced**
(the default, roots computed once per prime) and **fast** (precomputed roots,
lazy Harvey butterflies). One call, first prime. Each cell reports the best of
LMUL = 1, 2, 4. The last number in each cell is cycles per butterfly. 

**N = 1024** (5,120 butterflies). Cells: vector cycles (speedup over the balanced / fast scalar NTT, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | 124,517 (3.84× / 1.59×, 24.3) | 95,646 (4.99× / 2.07×, 18.7) | 52,126 (9.16× / 3.80×, 10.2) |
| `kl_reuse` | 106,103 (4.50× / 1.84×, 20.7) | 90,306 (5.29× / 2.19×, 17.6) | 34,418 (13.87× / 5.67×, 6.7) |
| `kl_lazy` | 101,962 (4.68× / 1.91×, 19.9) | 83,635 (5.71× / 2.37×, 16.3) | 36,135 (13.22× / 5.40×, 7.1) |
| `ct` | 622,538 (0.77× / 0.32×, 121.6) | 755,978 (0.63× / 0.26×, 147.7) | 559,530 (0.85× / 0.35×, 109.3) |
| scalar balanced (library default) | 477,538 (93.3) | | |
| scalar fast | 195,251–197,820 (38.1) | | |

**N = 2048** (11,264 butterflies). Cells: vector cycles (speedup over the balanced / fast scalar NTT, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | 280,815 (3.72× / 1.53×, 24.9) | 206,616 (5.05× / 2.08×, 18.3) | 105,476 (9.90× / 4.08×, 9.4) |
| `kl_reuse` | 239,520 (4.36× / 1.77×, 21.3) | 189,381 (5.51× / 2.24×, 16.8) | 72,863 (14.33× / 5.82×, 6.5) |
| `kl_lazy` | 220,153 (4.74× / 1.93×, 19.5) | 165,354 (6.31× / 2.56×, 14.7) | 71,434 (14.61× / 5.94×, 6.3) |
| `ct` | 1,303,444 (0.80× / 0.33×, 115.7) | 1,553,364 (0.67× / 0.28×, 137.9) | 1,127,412 (0.93× / 0.38×, 100.1) |
| scalar balanced (library default) | 1,043,845 (92.7) | | |
| scalar fast | 424,132–430,309 (37.7) | | |

**N = 4096** (24,576 butterflies). Cells: vector cycles (speedup over the balanced / fast scalar NTT, cycles per butterfly).

| Variant | LOW (VLEN=128) | MEDIUM (VLEN=512) | HIGH (VLEN=2048) |
|---|---:|---:|---:|
| `kl_v1` | 592,321 (3.82× / 1.57×, 24.1) | 430,538 (5.26× / 2.16×, 17.5) | 199,582 (11.35× / 4.66×, 8.1) |
| `kl_reuse` | 500,688 (4.52× / 1.83×, 20.4) | 383,845 (5.90× / 2.39×, 15.6) | 134,958 (16.79× / 6.78×, 5.5) |
| `kl_lazy` | 474,087 (4.78× / 1.93×, 19.3) | 340,344 (6.66× / 2.69×, 13.8) | 142,077 (15.95× / 6.44×, 5.8) |
| `ct` | 2,723,742 (0.83× / 0.34×, 110.8) | 3,189,662 (0.71× / 0.29×, 129.8) | 2,271,646 (1.00× / 0.41×, 92.4) |
| scalar balanced (library default) | 2,265,512 (92.2) | | |
| scalar fast | 915,674–930,036 (37.3) | | |

At N = 4096 the optimizations give, against `kl_v1`:

| | LOW | MEDIUM | HIGH |
|---|---:|---:|---:|
| `kl_reuse` (twiddles in registers) | −15 % | −11 % | **−32 %** |
| `kl_lazy` (+ lazy reduction) | **−20 %** | **−21 %** | −29 % |
| best speedup over the balanced scalar NTT | 3.82× → 4.78× | 5.26× → 6.66× | 11.35× → 16.79× |
| best speedup over the fast scalar NTT | 1.57× → 1.93× | 2.16× → 2.69× | 4.66× → 6.78× |

- **HIGH is memory-bound:** keeping the twiddles in registers brings it from
  8.1 to 5.5 cycles per butterfly (floor about 4). The lazy variant's final
  reduction pass adds memory traffic, so `kl_reuse` stays slightly faster.
- **LOW and MEDIUM are bound by their 32-bit ALU:** the lazy reduction (9
  instead of 12 arithmetic instructions per butterfly) gives the larger gain.
- **`ct` is slower than the scalar NTT everywhere** (1–2 butterflies per group
  in the last stages).

**Used by the encryption:** `kl_lazy` on LOW and MEDIUM, `kl_reuse` on HIGH.
The default in `rvv_ntt.h` is `kl_lazy`.
 The effect on the whole encryption is in `docs/vector coprocessors/rvv_profiling.md`.

