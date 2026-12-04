# Vector NTT variants

RVV implementations of SEAL-Embedded's negacyclic forward NTT (`ntt_inpl` in
`sw/SEAL_embedded/lib/ntt.c`). Tested with LMUL 1, 2, 4, and use no masked instructions (see
`../rvv.h`). The API and a one-line description of each variant are in
[`rvv_ntt.h`](rvv_ntt.h).

## Variants

| Variant | File | Algorithm | Multiply | Reduction | Twiddles | Extra RAM (besides the polynomial) |
|---|---|---|---|---|---|---|
| `kl_v1` | `ntt_kl_v1.c` | constant geometry (Korn-Lambiotte) | Shoup | full | reloaded for every strip; periodic patterns built by a scalar loop | roots + Shoup table + ping-pong buffer = 12N B, + VLEN·LMUL/4 B static |
| `kl_reuse` | `ntt_kl_reuse.c` | constant geometry | Shoup | full | loaded / built once (vid, vand, vrgather) and kept in registers | 12N B |
| `kl_lazy` | `ntt_kl_lazy.c` | constant geometry | Shoup | lazy (values in [0, 4q), as the library's fast mode) | as `kl_reuse` | 12N B |
| `ct` | `ntt_ct.c` | classic in-place Cooley-Tukey | Barrett | full | one scalar twiddle per group | roots = 4N B |

`ntt_common.c` holds what the KL variants share, the Shoup table
(`rvv_ntt_shoup_table`, computed once per prime) and a vector copy.

### Why these variants

The KL butterfly reads U and V from the two halves of the array with unit
stride and writes R1, R2 interleaved (stride 8 B), so every stage keeps the
vectors full. 
Instead, the NTT `ct` has only a group of
1–2 butterflies in its last stage, where this underutilization results in a computation slower than scalar code.

`kl_v1` moves 6 words per butterfly (U, V, W, W′, R1, R2). Vicuna's memory
interface moves one 32-bit word per cycle, so 6 cycles per butterfly is a hard
floor, about 6.3× the library's fast scalar NTT (37.8 cycles per butterfly).

- `kl_reuse` loads each twiddle vector once and keeps it in registers:
  - for stages with m < VL it builds the periodic pattern `roots[m + (k mod m)]`
    in registers (`vle32` of m twiddles, then `vid`, `vand`, `vrgather`);
  - for stages with m ≥ VL it reorders the loops so that all strips using the
    same twiddle slice run back to back.

  Traffic drops to about 4 words per butterfly (floor about 9.4× over fast
  scalar). This targets the memory-bound configuration (HIGH). It also removes
  the scalar pattern loop that made `kl_v1` prefer LMUL = 2 on HIGH.
- `kl_lazy` adds lazy reduction: 9 instead of 12 arithmetic instructions per
  butterfly. This targets the configurations whose 32-bit ALU is the
  bottleneck (LOW, MEDIUM). It requires q < 2³⁰ (true for all primes used;
  checked at run time).

## Selecting and testing

- **NTT used by the encryption** (`rvv_ckks_*.c`, sym/asym benchmarks): set with
  `-DRVV_NTT=RVV_NTT_KL_V1 | RVV_NTT_KL_REUSE | RVV_NTT_KL_LAZY`; the default is
  set in `rvv_ntt.h`. With the benchmark script use `--ntt kl_lazy`. The
  `CFG` line printed at start-up shows which one is compiled in (`ntt=...`).
- **Comparing the variants**: firmware selection `BENCH_SEL_NTT_VARIANTS` (or a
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

Each variant against the library's **fast** scalar NTT on the same core, one
call, first prime; best LMUL per cell. The last number in each cell is cycles
per butterfly. Verilator RTL simulation; every output is bit-identical to the
library's `ntt_inpl`.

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

At N = 4096 the optimizations give, against `kl_v1`:

| | LOW | MEDIUM | HIGH |
|---|---:|---:|---:|
| `kl_reuse` (twiddles in registers) | −15 % | −11 % | **−32 %** |
| `kl_lazy` (+ lazy reduction) | **−20 %** | **−21 %** | −29 % |
| best speedup over the fast scalar NTT | 1.57× → 1.96× | 2.16× → 2.73× | 4.66× → 6.78× |
| best speedup over the one-shot scalar NTT | 3.83× → 4.78× | 5.28× → 6.66× | 11.50× → 16.78× |

- **HIGH is memory-bound:** keeping the twiddles in registers brings it from
  8.1 to 5.5 cycles per butterfly (floor about 4). The lazy variant's final
  reduction pass adds memory traffic, so `kl_reuse` stays slightly faster.
- **LOW and MEDIUM are bound by their 32-bit ALU:** the lazy reduction (9
  instead of 12 arithmetic instructions per butterfly) gives the larger gain.
- **`ct` is slower than the scalar NTT everywhere** (1–2 butterflies per group
  in the last stages).

**Used by the encryption:** `kl_lazy` on LOW and MEDIUM, `kl_reuse` on HIGH.
The default in `rvv_ntt.h` is `kl_lazy`; HIGH is built with
`RVV_NTT=RVV_NTT_KL_REUSE` (script: `RVV_NTT_HIGH=KL_REUSE`). The effect on
the whole encryption is in `docs/vector coprocessors/rvv_profiling.md`.

Sources: `seal_bench_results/ntt_variants` (`kl_reuse`, `kl_lazy`) and
`seal_bench_results/ntt_fast` (`kl_v1`, `ct`; the `ct` speedups over the fast
NTT use the fast scalar time of a separate firmware build, ±1.5 %). The
"one-shot" row: `seal_bench_results/all_lmul4`, `lmul_sweep`, `e2e_best_ntt`.
