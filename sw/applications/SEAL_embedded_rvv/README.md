# SEAL_embedded_rvv: RVV benchmark of SEAL-Embedded CKKS encryption

This application measures how much faster CKKS encryption in [SEAL-Embedded](../../SEAL_embedded) runs when its polynomial arithmetic uses the Vicuna vector coprocessor (RISC-V Vector extension, Zve32x) instead of the CV32E40X scalar core.

For every operation it runs the **scalar** SEAL-Embedded code and the **RVV** code on the same inputs, checks that the outputs are **bit-identical**, and reports cycles, retired instructions and speedup.

Only encryption is vectorized. Encoding (`ckks_encode_base`) uses floating point and cannot be vectorized by Vicuna since it does not have a floating point unit. 
The encoding cost is reported for reference.

This folder is the prototype of a vectorized SEAL-Embedded library: the `kernels/` folder contains only RVV code and is meant to move into the library once it is stable.

## Layout

| Path | Contents |
|---|---|
| `kernels/rvv.h` | API of all RVV functions, LMUL setting |
| `kernels/rvv_poly_add_mod.c` | `rvv_poly_add_mod_inpl`: replaces `poly_add_mod_inpl` |
| `kernels/rvv_poly_neg_mod.c` | `rvv_poly_neg_mod_inpl`: replaces `poly_neg_mod_inpl` |
| `kernels/rvv_poly_mul_mod.c` | `rvv_poly_mul_mod_inpl`: replaces `poly_mult_mod_ntt_form_inpl` (Barrett) |
| `kernels/ntt/` | all vector NTT variants (`kl_v1`, `kl_reuse`, `kl_lazy`, `ct`), one file each, with `rvv_ntt.h` (API, `RVV_NTT` selection of the NTT used by the encryption) and a [README](kernels/ntt/README.md) comparing them |
| `kernels/rvv_ckks_sym.c` | `rvv_ckks_encode_encrypt_sym`: replaces `ckks_encode_encrypt_sym` |
| `kernels/rvv_ckks_asym.c` | `rvv_ckks_encode_encrypt_asym`: replaces `ckks_encode_encrypt_asym` |
| `main.c` | runs the benchmarks selected in `bench_config.h` |
| `bench_config.h` | what to run: selection mask, `N`, repetitions |
| `bench.c`, `bench.h` | counters, repeated measurement, result rows, summary |
| `bench_kernels.c` | kernel benchmarks |
| `bench_e2e_sym.c`, `bench_e2e_asym.c` | whole-function benchmarks with per-step breakdown |
| `scalar_ref.c` | scalar references: out-of-line wrappers of the `static inline` library functions (see Methodology), and the library's fast-mode NTT (`ntt_lazy_inpl`, compiled by the library only with `SE_NTT_TYPE 3`, copied unchanged) |
| `bench_profile.c` | scalar-only profile of the steps no other benchmark times: encoding steps (IFFT) and sampling (see below) |
| `scripts/bench_to_md.py` | turns UART logs into the results table of this README |
| `scripts/profile_to_md.py` | summary of one scalar profile run (one N, one library version): shares, per-step tables and SVG pie charts (used by `scripts/seal_benchmark/seal_embedded_profile.sh`) |

## What is measured

| Row group | Operation | Scalar side | RVV side |
|---|---|---|---|
| `kernel` | `poly_add_mod` | `poly_add_mod_inpl` | `rvv_poly_add_mod_inpl` |
| `kernel` | `poly_neg_mod` | `poly_neg_mod_inpl` | `rvv_poly_neg_mod_inpl` |
| `kernel` | `poly_mul_mod` | `poly_mult_mod_ntt_form_inpl` | `rvv_poly_mul_mod_inpl` |
| `kernel` | `ntt_shoup_table` | 64-bit division per twiddle | `rvv_ntt_shoup_table` |
| `kernel` | `ntt` | `ntt_inpl` | `rvv_ntt_inpl`: the NTT used by the encryption (`RVV_NTT`) |
| `kernel` | `ntt_ct` | `ntt_inpl` | `rvv_ntt_ct_inpl` (Cooley-Tukey, for comparison) |
| `kernel` | `ntt_fast` | library **fast** NTT mode (`ntt_lazy_inpl`, lazy Harvey butterflies, precomputed quotients) | `rvv_ntt_inpl`: the strongest scalar baseline |
| `ntt` | `kl_v1`, `kl_reuse`, `kl_lazy`, `ct` | library fast NTT mode | each variant of `kernels/ntt/` (selection `BENCH_SEL_NTT_VARIANTS`, not part of `BENCH_SEL_ALL`) |
| `sym_total` | encryption, all primes | `ckks_encode_encrypt_sym` (library) | `rvv_ckks_encode_encrypt_sym` |
| `sym_total` | `encrypt_sym_excl_sampling`: the same without sampling `a` | | |
| `sym_step` | each step of the above | same flow, scalar calls | same flow, RVV calls |
| `asym_total`, `asym_step` | same for public-key encryption | `ckks_encode_encrypt_asym` | `rvv_ckks_encode_encrypt_asym` |
| `setup` | `ntt_shoup_table`, once per prime, not in the totals | – | `rvv_ntt_shoup_table` |
| `encode` | `ckks_encode_base` | scalar only | – |
| `prof_encode`, `prof_sample_sym`, `prof_sample_asym` | encoding steps (placement, [root table copy], IFFT, scale/round) and per-message sampling (`ckks_sym_init`, `ckks_asym_init` step by step), **no vector code** | the library in the version it is built with (balanced or fast) | – (selection `BENCH_SEL_PROFILE`, not part of `BENCH_SEL_ALL`; with `-DBENCH_SCALAR_ONLY=1` the `sym`/`asym` jobs also skip the RVV versions). Script: `scripts/seal_benchmark/seal_embedded_profile.sh`; results: [scalar profiling](../../../docs/applications/seal-embedded/scalar_profiling.md) |


## How to run

The app needs the vector ISA string. Taking as example the ZCU104 FPGA (`TARGET=zcu104`), after programming the bitstream of the configuration under test:

```bash
make app PROJECT=SEAL_embedded_rvv TARGET=zcu104 ARCH=rv32imczve32x_zicsr
make openOCD_epflp                                   # shell 1
R=sw/applications/SEAL_embedded_rvv/results; mkdir -p $R
picocom -b 9600 -r -l --imap lfcrlf --logfile $R/<CONFIG>.log \
        /dev/serial/by-id/usb-FTDI_Quad_RS232-HS-if02-port0   # shell 2
riscv32-unknown-elf-gdb ./sw/build/main.elf           # shell 3: load, continue
```

In Verilator disable encoding since takes tens of millions of cycles. Example with `BENCH_N=1024`:

```bash
make app PROJECT=SEAL_embedded_rvv TARGET=sim ARCH=rv32imczve32x_zicsr \
     COMPILER_FLAGS="-DBENCH_ENCODE=0 -DBENCH_N=1024"
cd build/openhwgroup.org_systems_core-v-mini-mcu_0/sim-verilator
./Vtestharness +firmware=../../../sw/build/main.hex && cat uart0.log
```

Select what runs with `COMPILER_FLAGS` (several `-D` flags are allowed).

| Macro | Default | Meaning |
|---|---|---|
| `BENCH_SELECT` | `BENCH_SEL_ALL` | bit mask of `BENCH_SEL_*` in `bench_config.h` |
| `BENCH_N` | 4096 | ring degree: 1024, 2048 or 4096 |
| `BENCH_NPRIMES` | 0 (library default: 1, 1, 3) | number of RNS primes |
| `BENCH_REPS` | 3 | repetitions per measurement (minimum is reported) |
| `BENCH_ENCODE` | 1 | 1: encode a real message (and time it once); 0: random integer plaintext, use in Verilator |
| `RVV_LMUL` | 4 | register grouping used by the kernels: 1, 2 or 4 |
| `RVV_NTT` | see `kernels/ntt/rvv_ntt.h` | NTT used by the encryption: `RVV_NTT_KL_V1`, `RVV_NTT_KL_REUSE`, `RVV_NTT_KL_LAZY` |
| `RVV_MAX_VLEN` | 4096 | largest VLEN supported; sizes the static twiddle-pattern buffers of `rvv_ntt_inpl` (the benchmark script sets it to the configuration's VLEN) |

The run ends with a summary table and `BENCH PASSED` / `BENCH FAILED`; the program's exit code is 1 if any row failed.

Update the results below from the logs of the three configurations (run from this folder):

```bash
python3 scripts/bench_to_md.py results/LOW.log results/MEDIUM.log results/HIGH.log \
        --update README.md
```

## All configurations in simulation

`scripts/seal_benchmark/profile_vectorized_se_encryption.sh` builds a Verilator model of one configuration (preset below or custom) and runs the kernels, symmetric and asymmetric benchmarks for the chosen LMUL values and NTT variant as parallel simulations, e.g.

```bash
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config LOW --lmul "1 2 4" --ntt kl_lazy
```

It writes the results table to `seal_bench_results/<CFG>_m<LMULs>_<ntt>_<timestamp>/REPORT.md`. The scalar profile of the library (encoding, sampling, encryption, balanced or fast version) has its own script, `scripts/seal_benchmark/seal_embedded_profile.sh`. Both are described in [Seal_embedded_readme.md](../../../Seal_embedded_readme.md).

## Tested Vicuna configurations

| Name | `VREG_W` (VLEN) | Multiplier width | `VPROC_CONFIG` | `VPORT_POLICY` |
|---|---|---|---|---|
| LOW | 128 | 32 | `compact` | `some` |
| MEDIUM | 512 | 128 | `dual` | `few` |
| HIGH | 2048 | 1024 | `triple` | `some` |

The multiplier width follows from the other settings (Vicuna `config.mk`): 32 bit for `compact`; for `dual`/`triple` it is `VREG_W`/4 with `few`, `VREG_W`/2 with `some`, `VREG_W` with `many`. In `triple` the ALU pipeline has the same width as the multiplier with `many`, `VREG_W`/2 otherwise; in `dual` the ALU shares the 32-bit load/store pipeline.

In all three configurations Vicuna's memory interface is 32 bits wide (`XIF_MEM_W = 32`) since limited by XIF interface.
Vector loads and stores therefore move one 32-bit element per cycle regardless of VLEN, which limits the speedup of memory-bound kernels (`poly_add_mod`, `poly_neg_mod`) and makes wider configurations help mostly the multiply-heavy ones (NTT, `poly_mul_mod`).

## Methodology

- **Counters.** `mcycle` and `minstret` (64-bit). The cost of reading them is measured at start-up and subtracted. `instret` counts instructions retired by the CV32E40X.
- **Repetitions.** Every measurement in the `kernel` and `*_total` rows is  repeated `BENCH_REPS` times and the minimum is reported. X-HEEP has no  caches, so the spread (printed in the `RES` lines) should be a few cycles.  The `*_step` rows are single runs, summed over the primes.
- **Same inputs.**  Kernels use the same pseudo-random inputs (fixed seed) the same public key before every run.
- **Correctness.** Every RVV output is compared element by element with the scalar output. 
- **Fair scalar baseline.** Everything that is timed, scalar and RVV, is compiled with `-O2`, and the binary contains vector instructions only in the `rvv_*` functions (the compiler does not auto-vectorize the library). Only the benchmark's own bookkeeping code is compiled with `-Os`, to fit the 64 KB code memory. `scalar_ref.c` exists for this reason: some library functions (`poly_add_mod_inpl`, ...) are `static inline` in headers and would otherwise be compiled with `-Os` inside the benchmark files.
- **NTT baselines.** The library's default (one-shot) NTT computes its roots at run time and uses Barrett multiplication; its fast mode loads (root, quotient) pairs from flash and uses lazy Harvey butterflies. The vector NTT uses Shoup multiplication with precomputed quotients, like the fast mode, so the `ntt_fast` row (vector NTT vs. fast mode) is the comparison that isolates the gain of vectorization. For `ntt_fast` the fast-mode table is built from the one-shot roots and the Shoup table before timing; its output is checked to equal the one-shot NTT.
- **Memory.** For each NTT variant the firmware prints `MEM` lines with the RAM it needs (twiddle tables, work buffers, static arrays); the report adds the code size of each NTT from the firmware ELF and shows an "NTT memory" table.
- **Shoup table.** The RVV NTT uses Shoup multiplication, which needs one precomputed value per twiddle factor. Like a constant table, it is computed once per prime (`rvv_ntt_shoup_table`) and passed to the RVV functions. Its cost is reported separately (`setup` row) and is not part of the encryption totals or speedups.
- **Sampling of `a`.** Symmetric encryption samples a fresh uniform polynomial `a` with SHAKE-256 (scalar code, in both versions). It must be fresh for every encryption, otherwise two ciphertexts under the same key leak the difference of their messages, so it stays in the `ckks_encode_encrypt_sym` total. `encrypt_sym_excl_sampling` shows the same total without it, i.e. the part the vector unit can accelerate.

## Results

<!-- BENCH_RESULTS_BEGIN -->
Not measured yet.
<!-- BENCH_RESULTS_END -->

## Known limitations

- **Code memory.** `ram0` (code) is 64 KB and the app uses about 62 KB.
  Adding kernels will require larger code region in `sw/linker/link.ld.tpl`.
- **N.** 8192 and 16384 do not fit in X-HEEP's 512 KB of SRAM.
- **Library settings.** The RVV functions require `SE_NTT_TYPE` 1 or 2 (plain  roots table) and, for symmetric encryption, `SE_SK_TYPE` 2. 
  Other settings stop the build with an `#error`.