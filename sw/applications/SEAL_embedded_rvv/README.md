# SEAL_embedded_rvv: RVV benchmark of SEAL-Embedded CKKS encryption

This application measures how much faster CKKS encryption in [SEAL-Embedded](../../SEAL_embedded) runs when its polynomial arithmetic uses the vector extension of the [ANT-V](https://github.com/edge-group-polito/ANT-V) core (a subset of RISC-V Vector 1.0) instead of the scalar cve2 (CV32E20) core.

For every operation it runs the **scalar** SEAL-Embedded code and the **RVV** code on the same inputs, checks that the outputs are **bit-identical**, and reports cycles, retired instructions and speedup.

Only encryption is vectorized. Encoding (`ckks_encode_base`) uses floating point: the core has no FPU and the vector unit is integer-only (SEW 8/16/32), so encoding stays scalar.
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
| `RVV_NTT` | see `kernels/ntt/rvv_ntt.h` | NTT used by the encryption: `RVV_NTT_KL`, `RVV_NTT_KL_REUSE`, `RVV_NTT_KL_LAZY` |
| `RVV_MAX_VLEN` | 4096 | largest VLEN supported; sizes the static twiddle-pattern buffers of `rvv_ntt_inpl` (the benchmark script sets it to the configuration's VLEN) |

The run ends with a summary table and `BENCH PASSED` / `BENCH FAILED`; the program's exit code is 1 if any row failed.

Update the results below from the logs of the two configurations (run from this folder):

```bash
python3 scripts/bench_to_md.py results/VLEN2048.log results/VLEN4096.log \
        --update README.md
```

## All configurations in simulation

`scripts/seal_benchmark/profile_vectorized_se_encryption.sh` builds a Verilator model of one configuration (preset below or custom) and runs the kernels, symmetric and asymmetric benchmarks for the chosen LMUL values and NTT variant as parallel simulations, e.g.

```bash
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config VLEN2048 --lmul "1 2 4" --ntt kl_lazy
```

It writes the results table to `seal_bench_results/<CFG>_m<LMULs>_<ntt>_<timestamp>/REPORT.md`. The scalar profile of the library (encoding, sampling, encryption, balanced or fast version) has its own script, `scripts/seal_benchmark/seal_embedded_profile.sh`. Both are described in [Seal_embedded_readme.md](../../../Seal_embedded_readme.md).

## Configurations

The hardware presets are defined in `scripts/seal_benchmark/common.sh` (`CONFIGS`) and passed to `make mcu-gen CPU=cv32e20 RV32VX=<0|1> VLEN=<bits>`.

| Name | Core | `RV32VX` | `VLEN` | 32-bit elements per vector register | Vector registers in SRAM (32 × VLEN/8) |
|---|---|---|---|---|---|
| CVE2 | cve2, scalar baseline | 0 | – | – | – |
| VLEN2048 | ANT-V | 1 | 2048 | 64 | 8 KiB |
| VLEN4096 | ANT-V | 1 | 4096 | 128 | 16 KiB |

ANT-V executes vector instructions on cve2's 32-bit datapath (fracturable adder and multiplier) and keeps its 32 vector registers memory-mapped in the SoC SRAM (`vrf` linker section of `configs/seal_embedded.hjson`, 64 KiB at `0x70000`), accessed through the data memory port it shares with scalar loads and stores.

### Porting to ANT-V

The kernels were written for a full RVV 1.0 (Zve32x) unit. Besides the instructions ANT-V documents (`vsetvli`, `vle32`/`vse32`, `vsse32`, `vadd`, `vsub`, `vmul`, `vand`, `vminu`), they use `vmulhu.vv`/`.vx` (Barrett and Shoup multiplication), `vrgather.vv` and `vid.v` (periodic twiddle patterns of `kl_reuse`/`kl_lazy`), `vrsub.vx`/`.vi` and `vsrl.vi`, which are not in [ANT-V's supported instruction list](../../../hw/vendor/edge_group_polito_antv/README.md#4-supported-instructions).

[antv_rvv_test](../antv_rvv_test/README.md) runs each of these instructions, in the form the kernels use, on the Verilator model. On ANT-V rev 6981616 (VLEN2048 and VLEN4096 give the same result):

| Status | Instructions |
|---|---|
| work | `vsetvli` with an AVL register, `vle32.v`, `vse32.v`, `vadd.vv/.vx`, `vmul.vv/.vx`, `vminu.vv/.vx`, `vand.vx`, and register groups up to m8 |
| illegal instruction | `vmulhu.vv/.vx`, `vrgather.vv`, `vid.v`, `vrsub.vx/.vi`, `vsrl.vi` |
| wrong result | `vsub.vv/.vx` (operands reversed), `vsse32.v` (wrong address from the second element), `vsetvli rd, x0` (vl = 0) |

`rvv_vlmax()` and `rvv_vlmax_e32m1()` work around `vsetvli rd, x0` by passing AVL = ~0. The other issues remain, so the vector encryption does not yet run correctly on ANT-V. The causes, with their RTL locations, are in [antv_rvv_test/README.md](../antv_rvv_test/README.md#results-on-ant-v-rev-6981616). Its candidate patch fixes `vsub`, `vsse32` and `vsetvli rd, x0`, so only the five unimplemented instructions remain.

## Methodology

- **Counters.** `mcycle` and `minstret` (64-bit). The cost of reading them is measured at start-up and subtracted. `instret` counts instructions retired by the core (a vector instruction counts as one).
- **Repetitions.** Every measurement in the `kernel` and `*_total` rows is  repeated `BENCH_REPS` times and the minimum is reported. X-HEEP has no  caches, so the spread (printed in the `RES` lines) should be a few cycles.  The `*_step` rows are single runs, summed over the primes.
- **Same inputs.**  Kernels use the same pseudo-random inputs (fixed seed) the same public key before every run.
- **Correctness.** Every RVV output is compared element by element with the scalar output. 
- **Fair scalar baseline.** Everything that is timed, scalar and RVV, is compiled with `-O2`, and the binary contains vector instructions only in the `rvv_*` functions (the compiler does not auto-vectorize the library). Only the benchmark's own bookkeeping code is compiled with `-Os`, to fit the 64 KB code memory. `scalar_ref.c` exists for this reason: some library functions (`poly_add_mod_inpl`, ...) are `static inline` in headers and would otherwise be compiled with `-Os` inside the benchmark files.
- **NTT baselines.** The library's default (one-shot) NTT computes its roots at run time and uses Barrett multiplication; its fast mode loads (root, quotient) pairs from flash and uses lazy Harvey butterflies. The vector NTT uses Shoup multiplication with precomputed quotients, like the fast mode, so the `ntt_fast` row (vector NTT vs. fast mode) is the comparison that isolates the gain of vectorization. For `ntt_fast` the fast-mode table is built from the one-shot roots and the Shoup table before timing; its output is checked to equal the one-shot NTT.
- **Memory.** For each NTT variant the firmware prints `MEM` lines with the RAM it needs (twiddle tables, work buffers, static arrays); the report adds the code size of each NTT from the firmware ELF and shows an "NTT memory" table.
- **Shoup table.** The RVV NTT uses Shoup multiplication, which needs one precomputed value per twiddle factor. Like a constant table, it is computed once per prime (`rvv_ntt_shoup_table`) and passed to the RVV functions. Its cost is reported separately (`setup` row) and is not part of the encryption totals or speedups.
- **Sampling of `a`.** Symmetric encryption samples a fresh uniform polynomial `a` with SHAKE-256 (scalar code, in both versions). It must be fresh for every encryption, otherwise two ciphertexts under the same key leak the difference of their messages, so it stays in the `ckks_encode_encrypt_sym` total. `encrypt_sym_excl_sampling` shows the same total without it, i.e. the part the vector unit can accelerate.

## Known limitations

- **Code memory.** `ram0` (code) is 64 KB and the app uses about 62 KB.
- **N.** 8192 and 16384 do not fit in X-HEEP's 512 KB of SRAM.