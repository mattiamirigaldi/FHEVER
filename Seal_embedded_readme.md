# SEAL-Embedded on X-HEEP + Vicuna

This project accelerates the CKKS encryption of [SEAL-Embedded](https://github.com/microsoft/SEAL-Embedded) on X-HEEP (CV32E40X host) with the Vicuna RISC-V vector coprocessor, attached through CORE-V-XIF. It measures the speed-up in Verilator for three Vicuna sizes, and their area and timing on FPGA (ZCU104) and ASIC (TSMC 65 nm):

- LOW: `compact`, VLEN 128;
- MEDIUM: `dual`, VLEN 512;
- HIGH: `triple`, VLEN 2048.

| Task | Command | Details |
|---|---|---|
| Build the Verilator model (LOW shown) | `make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some`<br>`make verilator-sim FUSESOC_PARAM="--X_EXT=1"` | [integration_cvxif.md](docs/vector%20coprocessors/integration_cvxif.md) |
| Run an application | `make app PROJECT=SEAL_embedded_rvv ARCH=rv32imczve32x_zicsr`<br>`build/openhwgroup.org_systems_core-v-mini-mcu_0/sim-verilator/Vtestharness +firmware=sw/build/main.hex` | [SEAL_embedded_rvv/README.md](sw/applications/SEAL_embedded_rvv/README.md) |
| Scalar profile of the library | `scripts/seal_benchmark/seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"` | [scalar_profiling.md](docs/applications/seal-embedded/scalar_profiling.md), [script](scripts/seal_benchmark/seal_embedded_profile.sh), §2 |
| Vector benchmark (encryption + kernels), one configuration | `scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config LOW --lmul "1 2 4" --ntt kl_lazy` | [rvv_profiling.md](docs/vector%20coprocessors/rvv_profiling.md), [script](scripts/seal_benchmark/profile_vectorized_se_encryption.sh), §3 |
| FPGA: implement one design (LOW shown) | `make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some TARGET_TECH=fpga`<br>`make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1` | [fpga_REPORT.md §4](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md) |
| FPGA: all configurations | `scripts/fpga_eval/run_fpga_eval.sh LOW MEDIUM HIGH` | [fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md), [script](scripts/fpga_eval/run_fpga_eval.sh), §5 |
| ASIC: synthesize one design at one period | `PERIODS_VICUNA=13 scripts/asic_eval/run_asic_eval.sh LOW` | [DC scripts](scripts/synthesis/dc_shell/), §4 |
| ASIC: all configurations | `scripts/asic_eval/run_asic_eval.sh LOW MEDIUM HIGH` | [asic_REPORT.md](docs/vector%20coprocessors/implementation/asic/asic_REPORT.md), [script](scripts/asic_eval/run_asic_eval.sh), §4 |

All commands run from the repository root. Only `cv32e40x` works as host; `cv32e40px` hangs after forwarding vector instructions.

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
- `heap_size`, which mcu-gen writes into the linker script.

Every firmware of the benchmarks prints its peak heap use as `HEAP,<peak>,<size>`.


## Build Verilator model of X-HEEP + Vicuna
This guide covers configuring, building, and testing the Vicuna coprocessor inside X-HEEP.
How Vicuna is integrated into X-HEEP is explained in docs/vector coprocessors/integration_cvxif.md

Generate the Vicuna configuration package:

```bash
make config-vicuna
```

Setup  Vicuna parameter 
```shell
make config-vicuna VPROC_CONFIG=compact VREG_W=512 VLANE_W=256 VMEM_W=128 VPORT_POLICY=some
```

- `VPROC_CONFIG=compact` `VREG_W=64` `VPORT_POLICY=some` `TARGET_TECH=fgpa`
- `VPROC_CONFIG=compact` `VREG_W=64` `VPORT_POLICY=many` `TARGET_TECH=asic`


This produces the Vicuna configuration used by the subsequent `mcu-gen` step.
 
Generate the MCU (X-HEEP) with the CV32E40X host core and 16 memory banks:

```bash
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16
```

> ⚠️ **Note:** Currently, **only `cv32e40x` works**. The `cv32e40px` core hangs after forwarding the instructions.


## Compile applications with Vector instrucions

A simple standalone C test using RISC-V vector intrinsics to perform a basic multiply-accumulate operation over an array.
Changes to compiler :
```
# Arch options are any RISC-V ISA string supported by the CPU. Default 'rv32imc'
ARCH ?= rv32imczve32x_zicsr
```

### `vicuna_test`

Vector extension tests adapted from the original [Vicuna project](https://github.com/vproc/vicuna/tree/main/test).

* **`vaadd_8.S`**: Assembly test performing 8-bit vector addition (load, add 1 via `vaadd.vx`, store, return).
* **Integration Notes**:
* **C/C++ Entry Point:** X-HEEP expects a C/C++ entry point. Assembly tests are linked with a C `main.c` function.
* **Cache Removal:** Original `spill_cache` routines were removed since X-HEEP lacks a cache hierarchy.


## Run Verilator Simulation

Run the Verilator simulation with the CV-X-IF / vector extension enabled:

```bash
make verilator-sim JOBS=8 FUSESOC_PARAM="--X_EXT=1"
```

| Option | Value | Notes |
| --- | --- | --- |
| `JOBS` | `8` | Parallel build jobs (adjust to host) |
| `FUSESOC_PARAM` | `--X_EXT=1` | Enables the X-extension / CV-X-IF path; **required** for vector execution |

Also the cvxif param must be enabled
```
make verilator-sim JOBS=8 FUSESOC_PARAM="--X_EXT=1"
```

> The `--X_EXT=1` FuseSoC parameter is mandatory; without it the coprocessor path is not instantiated.

## 1. Precomputed parameters (adapter)

The library's "load" settings (fast version) read precomputed tables: the IFFT roots, the NTT roots with their Shoup quotients, the index map and the keys. They are kept per ring degree in `sw/SEAL_embedded/params/n1024`, `n2048` and `n4096`; the build uses `params/n$SE_PARAMS_N` (default 4096). The scripts set `SE_PARAMS_N` themselves.

To regenerate them, run the adapter of the SEAL-Embedded repository.
The SEAL-Embedded can be cloned from https://github.com/microsoft/SEAL-Embedded


## 2. Scalar profile of the library

This profile shows where the cycles of one message go on the CV32E40X alone (no vector code): encoding (IFFT), sampling (PRNG) and encryption (NTT, other). It covers symmetric and asymmetric encryption, for one or more ring degrees and library versions:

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

This benchmark compares the vector (RVV, Vicuna) and scalar versions of the whole encryption (symmetric and asymmetric, with per-step breakdown) and of every sub-kernel (`poly_add_mod`, `poly_neg_mod`, `poly_mul_mod`, NTTs), for **one** Vicuna configuration:

```bash
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config LOW    --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config MEDIUM --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config HIGH   --lmul "1 2 4" --ntt kl_reuse
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --vproc dual --vreg-w 1024 --vport some --lmul 4
```

| Option | Meaning |
|---|---|
| `--config NAME` | preset: `LOW` (compact, VLEN 128, some), `MEDIUM` (dual, 512, few), `HIGH` (triple, 2048, some) |
| `--vproc`, `--vreg-w`, `--vport` | custom configuration (`VPROC_CONFIG`, `VREG_W`, `VPORT_POLICY`) |
| `--lmul "L..."` | LMUL values: 1, 2, 4 (default 4) |
| `--ntt V` | vector NTT of the encryption: `kl_v1`, `kl_reuse`, `kl_lazy` (default: the one set in `kernels/ntt/rvv_ntt.h`) |
| `-n "N..."` | ring degrees (default `1024 2048 4096`) |
| `--benches "B..."` | default `kernels sym asym`. Also: single kernels (`ntt`, `ntt_fast`, `mul_mod`, ...) and `ntt_variants` (every NTT variant against the scalar fast NTT). `a+b` runs both in one simulation |
| `-j J`, `--results DIR`, `--rebuild-hw`, `--report-only DIR` | parallel simulations, results folder, force a Verilator rebuild, rewrite `REPORT.md` only |

**Output.** Results go to `seal_bench_results/<CFG>_m<LMULs>_<ntt>_<date>/`:
- `REPORT.md`: tables of cycles, speed-up, the per-step breakdown and NTT memory;
- one folder per job with `uart0.log`;
- `status.txt`.

The firmware and the measured operations are described in [sw/applications/SEAL_embedded_rvv/README.md](sw/applications/SEAL_embedded_rvv/README.md), and the NTT variants in [sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md](sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md).

## 4. ASIC synthesis

This step reports area and timing with Synopsys Design Compiler in TSMC 65 nm LP, for X-HEEP + Vicuna LOW / MEDIUM / HIGH, at several clock periods:

```bash
scripts/asic_eval/run_asic_eval.sh LOW MEDIUM HIGH
scripts/asic_eval/run_asic_eval.sh LOW MEDIUM            # subset
ELAB_ONLY=1 scripts/asic_eval/run_asic_eval.sh LOW       # only check that the RTL elaborates
scripts/asic_eval/run_asic_eval.sh --report-only synth_reports/asic_results/<run>
```

**Main environment variables:**
- `PERIODS_VICUNA` (ns, default `15 14.5 14 13.5 13`);
- `MAX_JOBS` / `MAX_JOBS_HIGH`: parallel compiles;
- `DC_CORES`;
- `DC_INIT`: the script that puts `dc_shell-t` in `PATH`.

**Output.** `synth_reports/asic_results/<date>/`, containing `REPORT.md`, `results.json` and `results.csv`.

**Run time.** From the recorded runs (five clock periods each): about 40 min for LOW, 42 min for MEDIUM and 3.7 h for HIGH. The DC scripts are in `scripts/synthesis/dc_shell/`, and the results in [docs/vector coprocessors/implementation/asic/asic_REPORT.md](docs/vector%20coprocessors/implementation/asic/asic_REPORT.md).

## 5. FPGA synthesis

This step runs Vivado implementation on the ZCU104 (area and timing) for X-HEEP + Vicuna LOW / MEDIUM / HIGH:

```bash
scripts/fpga_eval/run_fpga_eval.sh LOW MEDIUM HIGH
scripts/fpga_eval/run_fpga_eval.sh LOW HIGH               # subset
scripts/fpga_eval/run_fpga_eval.sh --report-only fpga_results/<run>
```

**Main environment variables:**
- `VIVADO_SETTINGS` (default Vivado 2022.2);
- `KEEP_DCP=0`, to skip archiving the routed checkpoints.

**Output.** `fpga_results/<date>/`, containing `REPORT.md` and the bitstreams.

**Run time.** One Vivado implementation per configuration, from the recorded runs: about 26 min for LOW, 28 min for MEDIUM and 100 min for HIGH. The build commands of each configuration and the results are in [docs/vector coprocessors/implementation/fpga/fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md).

To run the benchmark on the board after programming the bitstream:

```bash
make app PROJECT=SEAL_embedded_rvv TARGET=zcu104 ARCH=rv32imczve32x_zicsr
```
