# SEAL-Embedded on X-HEEP: cve2 vs ANT-V

This project accelerates the CKKS encryption of [SEAL-Embedded](https://github.com/microsoft/SEAL-Embedded) on X-HEEP with [ANT-V](https://github.com/edge-group-polito/ANT-V), the cve2 core extended with a subset of the RISC-V vector extension, and compares it with the scalar cve2 (CV32E20). It measures the speed-up in Verilator for two ANT-V sizes, and their area and timing on FPGA (ZCU104) and ASIC (TSMC 65 nm):

- CVE2: scalar baseline, `RV32VX=0`;
- VLEN2048: ANT-V, VLEN 2048 (vector registers: 32 × 256 B = 8 KiB of SRAM);
- VLEN4096: ANT-V, VLEN 4096 (vector registers: 32 × 512 B = 16 KiB of SRAM).

The presets are defined once in `scripts/seal_benchmark/common.sh` (`CONFIGS`) and passed to `make mcu-gen CPU=cv32e20 RV32VX=<0|1> VLEN=<bits>`.

> **Status.** ANT-V (rev 6981616) is vendored in `hw/vendor/edge_group_polito_antv` and wired into `cpu_subsystem.sv.tpl`: `RV32VX` and `VLEN` reach its `cve2_top`, and the Verilator model builds for all three configurations. [antv_rvv_test](sw/applications/antv_rvv_test/README.md) checks its vector instructions. Several that the SEAL_embedded_rvv kernels need are missing (`vmulhu`, `vrgather`, `vid`, `vrsub`, `vsrl`) or give wrong results (`vsub`, `vsse32`), so the vector encryption does not run correctly on ANT-V yet (see [its README](sw/applications/SEAL_embedded_rvv/README.md#porting-to-ant-v)). Results tables in the documentation are empty until the new system is benchmarked.

| Task | Command | Details |
|---|---|---|
| Build the Verilator model (VLEN2048 shown) | `make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048`<br>`make verilator-sim` | [xheep_integration.md](docs/applications/seal-embedded/xheep_integration.md) |
| Run an application | `make app PROJECT=SEAL_embedded_rvv ARCH=rv32imczve32x_zicsr`<br>`build/openhwgroup.org_systems_core-v-mini-mcu_0/sim-verilator/Vtestharness +firmware=sw/build/main.hex` | [SEAL_embedded_rvv/README.md](sw/applications/SEAL_embedded_rvv/README.md) |
| Scalar profile of the library (CVE2) | `scripts/seal_benchmark/seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"` | [scalar_profiling.md](docs/applications/seal-embedded/scalar_profiling.md), [script](scripts/seal_benchmark/seal_embedded_profile.sh), §2 |
| Vector benchmark (encryption + kernels), one ANT-V configuration | `scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config VLEN2048 --lmul "1 2 4" --ntt kl_lazy` | [rvv_profiling.md](docs/vector%20coprocessors/rvv_profiling.md), [script](scripts/seal_benchmark/profile_vectorized_se_encryption.sh), §3 |
| FPGA: implement one design (VLEN2048 shown) | `make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048`<br>`make vivado-fpga FPGA_BOARD=zcu104` | [fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md) |
| FPGA: all configurations (CVE2, VLEN2048, VLEN4096) | `scripts/fpga_eval/run_fpga_eval.sh` | [fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md), [script](scripts/fpga_eval/run_fpga_eval.sh), §5 |
| ASIC: synthesize one design at one period | `PERIODS_ANTV=13 scripts/asic_eval/run_asic_eval.sh VLEN2048` | [DC scripts](scripts/synthesis/dc_shell/), §4 |
| ASIC: all configurations (CVE2, VLEN2048, VLEN4096) | `scripts/asic_eval/run_asic_eval.sh` | [asic_REPORT.md](docs/vector%20coprocessors/implementation/asic/asic_REPORT.md), [script](scripts/asic_eval/run_asic_eval.sh), §4 |

All commands run from the repository root.

## 0. Prerequisites

The scripts set up the environment themselves:
- the conda env `core-v-mini-mcu` (fusesoc, hjson), placed **before** pyenv in `PATH`;
- the RISC-V toolchain in `~/tools/riscv`;
- Verilator 4.210 in `/tools/verilator/4.210/bin`;
- Verible in `~/software/verible/...`.

To override any of them, set `CONDA_ENV`, `RISCV`, `VERILATOR` or `VERIBLE`. If you work by hand and get `hjson` errors, run:

```bash
export PATH="$HOME/miniconda3/envs/core-v-mini-mcu/bin:$PATH"
```

The memory map comes from `configs/seal_embedded.hjson`:
- 64 KB of code;
- 384 KB of data (rodata, heap, stack);
- 64 KB `vrf` section at `0x70000`, where ANT-V keeps its 32 vector registers (32 × VLEN/8 bytes);
- `heap_size`, which mcu-gen writes into the linker script.

Every firmware of the benchmarks prints its peak heap use as `HEAP,<peak>,<size>`.

## Build the Verilator model

Generate X-HEEP with the cve2 core and 16 memory banks, with ANT-V's vector extension on or off, then build the model:

```bash
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048  # ANT-V, VLEN 2048
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=0            # scalar cve2
make verilator-sim
```

| Option | Meaning |
| --- | --- |
| `RV32VX` | 1: vector extension on (ANT-V), 0: scalar cve2. Used only with `CPU=cv32e20`; the Makefile default is 1 |
| `VLEN` | bits per vector register, a power of two; pass it explicitly (the Makefile default is not a power of two) |

## Compile applications with vector instructions

Vector code needs the vector ISA string:

```
# Arch options are any RISC-V ISA string supported by the CPU. Default 'rv32imc'
ARCH ?= rv32imczve32x_zicsr
```

## 1. Precomputed parameters (adapter)

The library's "load" settings (fast version) read precomputed tables: the IFFT roots, the NTT roots with their Shoup quotients, the index map and the keys. They are kept per ring degree in `sw/SEAL_embedded/params/n1024`, `n2048` and `n4096`; the build uses `params/n$SE_PARAMS_N` (default 4096). The scripts set `SE_PARAMS_N` themselves.

To regenerate them, run the adapter of the SEAL-Embedded repository.
The SEAL-Embedded can be cloned from https://github.com/microsoft/SEAL-Embedded


## 2. Scalar profile of the library

This profile shows where the cycles of one message go on the scalar cve2 (configuration CVE2, no vector code): encoding (IFFT), sampling (PRNG) and encryption (NTT, other). It covers symmetric and asymmetric encryption, for one or more ring degrees and library versions:

- **balanced**: the library defaults. IFFT roots are computed on the fly, and NTT roots once per prime.
- **fast**: IFFT roots and NTT roots (with Shoup quotients) are loaded from `params/n<N>`.

```bash
scripts/seal_benchmark/seal_embedded_profile.sh -n 4096 -v balanced
scripts/seal_benchmark/seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"
```
It can also take as flag `--verify` that runs the library calls once more and checks the timed steps against them 


**Output.** Each (N, version) produces:
- `scripts/seal_benchmark/output/se_profile_n<N>_<version>.md`: shares, cycles per component, encoding / sampling / encryption steps, and checks;
- `se_profile_n<N>_<version>.svg`: pie charts.

The logs go to `build/seal_profile/<date>/`.

The method and the results are explained in [docs/applications/seal-embedded/scalar_profiling.md](docs/applications/seal-embedded/scalar_profiling.md).

## 3. Vectorized encryption benchmark

This benchmark compares the vector (RVV, ANT-V) and scalar versions of the whole encryption (symmetric and asymmetric, with per-step breakdown) and of every sub-kernel (`poly_add_mod`, `poly_neg_mod`, `poly_mul_mod`, NTTs), for **one** ANT-V configuration. Both versions run in the same firmware on the same core, so the scalar columns are the library on ANT-V's scalar (cve2) pipeline:

```bash
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config VLEN2048 --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config VLEN4096 --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --vlen 1024 --lmul 4
```

| Option | Meaning |
|---|---|
| `--config NAME` | ANT-V preset: `VLEN2048` (VLEN 2048) or `VLEN4096` (VLEN 4096), see `CONFIGS` in `scripts/seal_benchmark/common.sh` |
| `--vlen W` | custom configuration: VLEN = W bits (power of two); with `--config`, overrides its VLEN |
| `--lmul "L..."` | LMUL values: 1, 2, 4 (default 4) |
| `--ntt V` | vector NTT of the encryption: `kl_v1`, `kl_reuse`, `kl_lazy` (default: the one set in `kernels/ntt/rvv_ntt.h`) |
| `-n "N..."` | ring degrees (default `1024 2048 4096`) |
| `--benches "B..."` | default `kernels sym asym`. Also: single kernels (`ntt`, `ntt_fast`, `mul_mod`, ...) and `ntt_variants` (every NTT variant against the scalar fast NTT). `a+b` runs both in one simulation |
| `-j J`, `--results DIR`, `--rebuild-hw`, `--report-only DIR` | parallel simulations, results folder, force a Verilator rebuild, rewrite `REPORT.md` only |

**Output.** Results go to `seal_bench_results/<CFG>_m<LMULs>_<ntt>_<date>/`:
- `REPORT.md`: tables of cycles, speed-up, the per-step breakdown and NTT memory;
- one folder per job with `uart0.log`;
- `core_v_mini_mcu_pkg.sv`: the generated package of the simulated configuration (`RV32VX`, `VLEN`);
- `status.txt`.

The firmware and the measured operations are described in [sw/applications/SEAL_embedded_rvv/README.md](sw/applications/SEAL_embedded_rvv/README.md), and the NTT variants in [sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md](sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md).

## 4. ASIC synthesis

This step reports area and timing with Synopsys Design Compiler in TSMC 65 nm LP, for X-HEEP + CVE2 and X-HEEP + ANT-V VLEN2048 / VLEN4096, at several clock periods:

```bash
scripts/asic_eval/run_asic_eval.sh                          # all: CVE2 VLEN2048 VLEN4096
scripts/asic_eval/run_asic_eval.sh CVE2 VLEN4096            # subset, in that order
RESULTS_DIR=synth_reports/asic_results/<run> scripts/asic_eval/run_asic_eval.sh VLEN4096   # add to an existing run
ELAB_ONLY=1 scripts/asic_eval/run_asic_eval.sh VLEN2048     # only check that the RTL elaborates
scripts/asic_eval/run_asic_eval.sh --report-only synth_reports/asic_results/<run>
```

The configurations (`make mcu-gen` parameters) are set in `HWPARAMS` at the top of the script.

**Main environment variables:**
- `PERIODS_ANTV` (ns, default `15 14.5 14 13.5 13`) and `PERIODS_CVE2` (ns, default `14 10`);
- `MAX_JOBS` (default 3): parallel DC compiles per configuration; `MAX_JOBS_<CFG>` overrides it for one configuration, e.g. `MAX_JOBS_VLEN4096=1`;
- `DC_CORES` (default 8): cores per DC compile;
- `DC_INIT`: the script that puts `dc_shell-t` in `PATH`;
- `RESULTS_DIR` (default `synth_reports/asic_results/<date>`), `CONDA_ENV` (default `core-v-mini-mcu`);
- `ELAB_ONLY=1`: stop after the DC elaboration of each configuration;
- `REF_PERIOD` (ns, default 14): reference clock period of the area and overhead tables of `REPORT.md` (read by `scripts/asic_eval/make_report.py`).

**Output.** `synth_reports/asic_results/<date>/`, containing `REPORT.md`, `results.json` and `results.csv`. The DC scripts are in `scripts/synthesis/dc_shell/`, and the results in [docs/vector coprocessors/implementation/asic/asic_REPORT.md](docs/vector%20coprocessors/implementation/asic/asic_REPORT.md).

## 5. FPGA synthesis

This step runs Vivado implementation on the ZCU104 (area and timing) for X-HEEP + CVE2 and X-HEEP + ANT-V VLEN2048 / VLEN4096:

```bash
scripts/fpga_eval/run_fpga_eval.sh                          # all: CVE2 VLEN2048 VLEN4096
scripts/fpga_eval/run_fpga_eval.sh VLEN4096 CVE2            # subset, in that order
RESULTS_DIR=fpga_results/<run> scripts/fpga_eval/run_fpga_eval.sh CVE2   # add to an existing run
scripts/fpga_eval/run_fpga_eval.sh --report-only fpga_results/<run>
```

The configurations (`make mcu-gen` parameters) are set in `HWPARAMS` at the top of the script.

**Main environment variables:**
- `RESULTS_DIR` (default `fpga_results/<date>`);
- `CONDA_ENV` (default `core-v-mini-mcu`);
- `VIVADO_SETTINGS` (default Vivado 2022.2);
- `KEEP_DCP=0`, to skip archiving the routed checkpoints.

**Output.** `fpga_results/<date>/`, containing `REPORT.md` and the bitstreams. The build commands of each configuration and the results are in [docs/vector coprocessors/implementation/fpga/fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md).

To run the benchmark on the board after programming the bitstream:

```bash
make app PROJECT=SEAL_embedded_rvv TARGET=zcu104 ARCH=rv32imczve32x_zicsr
```
