# SEAL-Embedded on X-HEEP + ANT-V

This branch accelerates the CKKS encryption of [SEAL-Embedded](https://github.com/microsoft/SEAL-Embedded) with the [ANT-V](https://github.com/edge-group-polito/ANT-V) RISC-V vector processor (Zve32x subset).
ANT-V extends the two-stage CVE2 (CV32E20) core of X-HEEP: on a vector instruction, its vector controller takes over the scalar pipeline and runs the operation on the existing ALU, multiplier and load-store unit, one 32-bit slice at a time.
Its 32 vector registers are mapped to the system SRAM.
The branch provides:

- **Simulation:** cycle counts of the scalar and vectorized encryption, measured in Verilator;
- **FPGA synthesis:** area and timing on the ZCU104 board;
- **ASIC synthesis:** area and timing in a 65-nm LP CMOS technology.

Each step compares the ANT-V configurations below with the scalar CVE2 baseline.

## ANT-V configurations

The configurations are the presets of `scripts/seal_benchmark/common.sh` (`CONFIGS`).
They are generated with `make mcu-gen CPU=cv32e20 RV32VX=<0|1> VLEN=<bits> DOUBLE_IF=<0|1>`.
The paper evaluates `DOUBLE_IF_VLEN2048`.

| | CVE2 | SINGLE_IF_VLEN2048 | SINGLE_IF_VLEN4096 | DOUBLE_IF_VLEN2048 | DOUBLE_IF_VLEN4096 |
| --- | --- | --- | --- | --- | --- |
| Core | scalar CVE2 (baseline) | ANT-V | ANT-V | ANT-V | ANT-V |
| `RV32VX` | 0 | 1 | 1 | 1 | 1 |
| VLEN (`VLEN`, bits) | – | 2048 | 4096 | 2048 | 4096 |
| VRF interface (`DOUBLE_IF`) | – | single: data port (0) | single: data port (0) | double: data + instruction ports (1) | double: data + instruction ports (1) |
| Vector registers in SRAM (32 × VLEN/8) | – | 8 KiB | 16 KiB | 8 KiB | 16 KiB |
| Bus and memory (`configs/`) | `seal_embedded.hjson`: onetoM bus, 16 banks | `seal_embedded.hjson`: onetoM bus, 16 banks | `seal_embedded.hjson`: onetoM bus, 16 banks | `seal_embedded_double_if.hjson`: NtoM bus, 14 banks + 2 interleaved banks for the VRF | `seal_embedded_double_if.hjson`: NtoM bus, 14 banks + 2 interleaved banks for the VRF |
| 32-bit elements per instruction (LMUL = 1 / 4) | – | 64 / 256 | 128 / 512 | 64 / 256 | 128 / 512 |

`VLEN2048` and `VLEN4096` are the former names of `SINGLE_IF_VLEN2048` and `SINGLE_IF_VLEN4096`; the FPGA and ASIC scripts still use them.

ANT-V's datapath is 32 bits wide in every configuration: VLEN sets how many elements one instruction covers, not how many are processed per cycle.
With the double VRF interface, the data port accesses the even words of each vector register and the instruction port the odd ones.
The two words sit in different interleaved banks, so the NtoM crossbar serves both ports in parallel and the bandwidth towards the VRF doubles.

## Prerequisites

| Tool | Version |
| --- | --- |
| Conda environment `core-v-mini-mcu` | Python 3.8, FuseSoC (fork in `python-requirements.txt`) |
| RISC-V GCC | 13.2.0 |
| Verilator | 4.210 |
| Verible | v0.0-3509-gc0a11ef3 |
| AMD Vivado (FPGA only) | 2022.2 |
| Synopsys Design Compiler (ASIC only) | R-2020.09 |

The full list, with installation links, is in the README of the `main` branch.

The benchmark scripts set up the environment themselves.
They expect the RISC-V toolchain in `~/tools/riscv`, Verilator in `/tools/verilator/4.210/bin` and Verible in `~/software/verible/...`.
To use other locations, set `CONDA_ENV`, `RISCV`, `VERILATOR` or `VERIBLE`.
If you work by hand and get `hjson` errors, put the conda environment before pyenv in `PATH`:

```bash
export PATH="$HOME/miniconda3/envs/core-v-mini-mcu/bin:$PATH"
```

The memory map comes from `configs/seal_embedded.hjson` (`configs/seal_embedded_double_if.hjson` with `DOUBLE_IF=1`, same address map):

- 64 KB of code;
- 384 KB of data (rodata, heap, stack);
- the 64 KB `vrf` section at `0x70000`, where ANT-V keeps its 32 vector registers (32 × VLEN/8 bytes).

`make mcu-gen` writes its `heap_size` into the linker script.
Every benchmark firmware prints its peak heap use as `HEAP,<peak>,<size>`.

## Simulation

How SEAL-Embedded is built in X-HEEP is explained in [docs/applications/seal-embedded/xheep_integration.md](docs/applications/seal-embedded/xheep_integration.md).
ANT-V itself is described in its [vendored README](hw/vendor/edge_group_polito_antv/README.md).

### Build the Verilator model

For example, for `SINGLE_IF_VLEN2048`:

```bash
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048
make verilator-sim
```

For `DOUBLE_IF_VLEN2048`:

```bash
make mcu-gen CPU=cv32e20 RV32VX=1 VLEN=2048 DOUBLE_IF=1
make verilator-sim DOUBLE_IF=1
```

For the scalar baseline CVE2, use `RV32VX=0`. For VLEN 4096, set `VLEN=4096`.

| Option | Meaning |
| --- | --- |
| `RV32VX` | 1: vector extension on (ANT-V); 0: scalar CVE2. Used only with `CPU=cv32e20` |
| `VLEN` | bits per vector register, a power of two |
| `DOUBLE_IF` | 1: double VRF interface. Pass the same value to `make mcu-gen` and to the simulation and synthesis targets. It selects `configs/seal_embedded_double_if.hjson`, so do not set `MEMORY_BANKS` |

Add `JOBS=<n>` to `make verilator-sim` to set the number of parallel build jobs.

### Compile applications with vector instructions

Vector code is compiled with:

```makefile
ARCH ?= rv32imczve32x_zicsr
```

`sw/applications/antv_rvv_test` checks which RVV 1.0 instructions ANT-V implements, against a scalar golden model.
An unimplemented instruction raises an illegal-instruction exception, which the test reports as `UNSUPPORTED`.
How to run it is explained in [its README](sw/applications/antv_rvv_test/README.md).

### Precomputed parameters

The library's *fast* settings read precomputed tables:

- the IFFT roots;
- the NTT roots, with their Shoup quotients;
- the index map;
- the keys.

They are stored per ring degree in `sw/SEAL_embedded/params/n1024`, `n2048` and `n4096`.
The build uses `params/n$SE_PARAMS_N`, by default 4096; the scripts set `SE_PARAMS_N` themselves.
To regenerate the tables, run the adapter of the [SEAL-Embedded repository](https://github.com/microsoft/SEAL-Embedded).

### Scalar profile of the library

This profile shows where the cycles of one message go on the scalar CVE2 alone (configuration CVE2), without vector code.
It covers the encoding (IFFT), the sampling (PRNG) and the encryption (NTT and the rest), for symmetric and asymmetric encryption.
It runs for one or more ring degrees, and for two versions of the library:

- **balanced**: the library defaults. The IFFT roots are computed on the fly, and the NTT roots once per prime.
- **fast**: the IFFT roots and the NTT roots (with their Shoup quotients) are loaded from `params/n<N>`.

```bash
scripts/seal_benchmark/seal_embedded_profile.sh -n 4096 -v balanced
scripts/seal_benchmark/seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"
```

With `--verify`, the script runs the library calls once more and checks the timed steps against them.

**Output.** For each (N, version):

- `scripts/seal_benchmark/output/se_profile_n<N>_<version>.md`: shares, cycles per component, encoding, sampling and encryption steps, and checks;
- `se_profile_n<N>_<version>.svg`: pie charts.

The logs go to `build/seal_profile/<date>/`.

**Results:** [docs/applications/seal-embedded/scalar_profiling.md](docs/applications/seal-embedded/scalar_profiling.md).

### Vectorized encryption benchmark

This benchmark compares the vector and scalar versions, for **one** ANT-V configuration per run, of:

- the whole encryption, symmetric and asymmetric, with a per-step breakdown;
- every kernel: `poly_add_mod`, `poly_neg_mod`, `poly_mul_mod` and the NTTs.

Both versions run in the same firmware on the same core, so the scalar results are the library running on ANT-V's scalar (CVE2) pipeline.

```bash
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config DOUBLE_IF_VLEN2048 --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config SINGLE_IF_VLEN4096 --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --vlen 1024 --lmul 4
```

| Option | Meaning |
| --- | --- |
| `--config NAME` | preset: `SINGLE_IF_VLEN2048`, `SINGLE_IF_VLEN4096`, `DOUBLE_IF_VLEN2048` or `DOUBLE_IF_VLEN4096` (see [ANT-V configurations](#ant-v-configurations)) |
| `--vlen W` | custom configuration: VLEN = W bits (power of two), single VRF interface. With `--config`, overrides the preset's VLEN |
| `--lmul "L..."` | LMUL values: 1, 2, 4 (default 4) |
| `--ntt V` | vector NTT of the encryption: `kl_v1`, `kl_reuse` or `kl_lazy` (default: the one set in `kernels/ntt/rvv_ntt.h`) |
| `-n "N..."` | ring degrees (default `1024 2048 4096`) |
| `--benches "B..."` | default `kernels sym asym`. Also single kernels (`ntt`, `ntt_fast`, `mul_mod`, ...) and `ntt_variants` (every NTT variant against the scalar fast NTT). `a+b` runs both in one simulation |
| `-j J` | number of parallel simulations |
| `--results DIR` | results folder |
| `--rebuild-hw` | force a rebuild of the Verilator model |
| `--report-only DIR` | only rewrite `REPORT.md` |

**Output.** `seal_bench_results/<CFG>_m<LMULs>_<ntt>_<date>/`, containing:

- `REPORT.md`: cycles, speedups, the per-step breakdown and the NTT memory;
- one folder per job, with its `uart0.log`;
- `core_v_mini_mcu_pkg.sv`: the generated package of the simulated configuration (`RV32VX`, `VLEN`);
- `status.txt`.

The firmware and the measured operations are described in [sw/applications/SEAL_embedded_rvv/README.md](sw/applications/SEAL_embedded_rvv/README.md), and the NTT variants in [sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md](sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md).

**Results:** [docs/vector coprocessors/rvv_profiling.md](docs/vector%20coprocessors/rvv_profiling.md).

## FPGA synthesis

This step runs the Vivado implementation of X-HEEP + CVE2 and X-HEEP + ANT-V on the ZCU104 board (Zynq UltraScale+ `xczu7ev-ffvc1156-2-e`) and reports area and timing:

```bash
scripts/fpga_eval/run_fpga_eval.sh                                       # all: CVE2 VLEN2048 VLEN4096
scripts/fpga_eval/run_fpga_eval.sh VLEN4096 CVE2                         # subset, in that order
RESULTS_DIR=fpga_results/<run> scripts/fpga_eval/run_fpga_eval.sh CVE2   # add to an existing run
scripts/fpga_eval/run_fpga_eval.sh --report-only fpga_results/<run>
```

The configurations (`make mcu-gen` parameters) are set in `HWPARAMS` at the top of the script.

**Environment variables:**

- `VIVADO_SETTINGS`: the Vivado `settings64.sh` (default: Vivado 2022.2);
- `RESULTS_DIR`: results folder (default `fpga_results/<date>`);
- `CONDA_ENV`: conda environment (default `core-v-mini-mcu`);
- `KEEP_DCP=0`: do not archive the routed checkpoints.

**Output.** `fpga_results/<date>/`, containing `REPORT.md` and the bitstreams.

To run the benchmark on the board after programming the bitstream:

```bash
make app PROJECT=SEAL_embedded_rvv TARGET=zcu104 ARCH=rv32imczve32x_zicsr
```

**Results and build commands of each configuration:** [docs/vector coprocessors/implementation/fpga/fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md).

## ASIC synthesis

This step synthesizes X-HEEP + CVE2 and X-HEEP + ANT-V with Synopsys Design Compiler in a 65-nm LP CMOS technology (worst-case corner), at several clock periods, and reports area and timing:

```bash
scripts/asic_eval/run_asic_eval.sh                                       # all: CVE2 VLEN2048 VLEN4096
scripts/asic_eval/run_asic_eval.sh CVE2 VLEN4096                         # subset, in that order
RESULTS_DIR=synth_reports/asic_results/<run> scripts/asic_eval/run_asic_eval.sh VLEN4096   # add to an existing run
ELAB_ONLY=1 scripts/asic_eval/run_asic_eval.sh VLEN2048                  # only check that the RTL elaborates
scripts/asic_eval/run_asic_eval.sh --report-only synth_reports/asic_results/<run>
```

The configurations (`make mcu-gen` parameters) are set in `HWPARAMS` at the top of the script.

**Environment variables:**

- `PERIODS_ANTV`: clock periods in ns for ANT-V (default `15 14.5 14 13.5 13`);
- `PERIODS_CVE2`: clock periods in ns for CVE2 (default `14 10`);
- `MAX_JOBS`: parallel compiles per configuration (default 3); `MAX_JOBS_<CFG>` overrides it for one configuration, e.g. `MAX_JOBS_VLEN4096=1`;
- `DC_CORES`: cores per Design Compiler run (default 8);
- `DC_INIT`: the script that puts `dc_shell-t` in `PATH`;
- `RESULTS_DIR`: results folder (default `synth_reports/asic_results/<date>`);
- `CONDA_ENV`: conda environment (default `core-v-mini-mcu`);
- `ELAB_ONLY=1`: stop after the elaboration of each configuration;
- `REF_PERIOD`: clock period in ns of the area and overhead tables of `REPORT.md` (default 14).

**Output.** `synth_reports/asic_results/<date>/`, containing `REPORT.md`, `results.json` and `results.csv`.
The Design Compiler scripts are in `scripts/synthesis/dc_shell/`.

**Results:** [docs/vector coprocessors/implementation/asic/asic_REPORT.md](docs/vector%20coprocessors/implementation/asic/asic_REPORT.md).
