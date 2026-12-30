# SEAL-Embedded on X-HEEP + Vicuna

This branch accelerates the CKKS encryption of [SEAL-Embedded](https://github.com/microsoft/SEAL-Embedded) with the [Vicuna](https://github.com/vproc/vicuna) RISC-V vector coprocessor (Zve32x).
Vicuna is attached to the CV32E40X host core of X-HEEP through the CORE-V eXtension Interface (CV-X-IF).
The branch provides:

- **Simulation:** cycle counts of the scalar and vectorized encryption, measured in Verilator;
- **FPGA synthesis:** area and timing on the ZCU104 board;
- **ASIC synthesis:** area and timing in a 65-nm LP CMOS technology.

Each of the three steps covers the three Vicuna configurations below.

## Vicuna configurations

The three configurations, presented in the Vicuna paper, target small, balanced and high-performance designs.
In all of them, the load-store pipeline is 32 bits wide, the same width as the X-HEEP system bus.

| | LOW | MEDIUM | HIGH |
| --- | --- | --- | --- |
| Target | small | balanced | high performance |
| `VPROC_CONFIG` | `compact` | `dual` | `triple` |
| VLEN (`VREG_W`, bits) | 128 | 512 | 2048 |
| Port policy (`VPORT_POLICY`) | `some` | `few` | `some` |
| Vector pipelines (width: units) | 32 bit: VLSU, VALU, VMUL, VSLD, VELEM | 32 bit: VLSU, VALU, VELEM<br>128 bit: VMUL, VSLD | 32 bit: VLSU<br>1024 bit: VALU, VELEM<br>1024 bit: VMUL, VSLD |
| Vector register file size | 512 B | 2 KiB | 8 KiB |
| VRF read / write ports | 2 / 1 | 3 / 1 | 5 / 2 |
| 32-bit elements per instruction (LMUL = 1 / 4) | 4 / 16 | 16 / 64 | 64 / 256 |

The units are the vector load-store unit (VLSU), ALU (VALU), multiplier (VMUL), slide unit (VSLD) and element unit (VELEM).
The port policy sets the width of the multiplier pipeline: VLEN/4 for `few`, VLEN/2 for `some`.
The read-port count includes the port of the mask register `v0`.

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

The memory map comes from `configs/seal_embedded.hjson`: 64 KB of code and 384 KB of data (rodata, heap, stack).
`make mcu-gen` writes its `heap_size` into the linker script.
Every benchmark firmware prints its peak heap use as `HEAP,<peak>,<size>`.

## Simulation

How Vicuna is connected to CV32E40X through CV-X-IF is explained in [docs/vector coprocessors/integration_cvxif.md](docs/vector%20coprocessors/integration_cvxif.md).
How SEAL-Embedded is built in X-HEEP is explained in [docs/applications/seal-embedded/xheep_integration.md](docs/applications/seal-embedded/xheep_integration.md).

### Build the Verilator model

`make mcu-gen` first runs `make config-vicuna`, which generates the Vicuna configuration package, so one command sets up both. For example, for LOW:

```bash
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some
make verilator-sim FUSESOC_PARAM="--X_EXT=1"
```

For MEDIUM and HIGH, use the `VPROC_CONFIG`, `VREG_W` and `VPORT_POLICY` values from the table above.
`--X_EXT=1` is required: without it, the CV-X-IF path and the coprocessor are not instantiated.
Add `JOBS=<n>` to `make verilator-sim` to set the number of parallel build jobs.

> ⚠️ **Note:** only `cv32e40x` works as the host core. With `cv32e40px`, the system hangs after the instructions are forwarded to Vicuna.

### Compile applications with vector instructions

Vector code is compiled with:

```makefile
ARCH ?= rv32imczve32x_zicsr
```

`sw/applications/vicuna_test` contains vector tests adapted from the [Vicuna project](https://github.com/vproc/vicuna/tree/main/test).
For example, `vaadd_8.S` loads 8-bit elements, adds 1 with `vaadd.vx` and stores the result.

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

This profile shows where the cycles of one message go on CV32E40X alone, without vector code.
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

This benchmark compares the vector and scalar versions, for **one** Vicuna configuration per run, of:

- the whole encryption, symmetric and asymmetric, with a per-step breakdown;
- every kernel: `poly_add_mod`, `poly_neg_mod`, `poly_mul_mod` and the NTTs.

```bash
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config LOW    --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config MEDIUM --lmul "1 2 4" --ntt kl_lazy
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --config HIGH   --lmul "1 2 4" --ntt kl_reuse
scripts/seal_benchmark/profile_vectorized_se_encryption.sh --vproc dual --vreg-w 1024 --vport some --lmul 4
```

| Option | Meaning |
| --- | --- |
| `--config NAME` | preset: `LOW`, `MEDIUM` or `HIGH` (see [Vicuna configurations](#vicuna-configurations)) |
| `--vproc`, `--vreg-w`, `--vport` | custom configuration (`VPROC_CONFIG`, `VREG_W`, `VPORT_POLICY`) |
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
- `status.txt`.

The firmware and the measured operations are described in [sw/applications/SEAL_embedded_rvv/README.md](sw/applications/SEAL_embedded_rvv/README.md), and the NTT variants in [sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md](sw/applications/SEAL_embedded_rvv/kernels/ntt/README.md).

**Results:** [docs/vector coprocessors/rvv_profiling.md](docs/vector%20coprocessors/rvv_profiling.md).

## FPGA synthesis

This step runs the Vivado implementation of X-HEEP + Vicuna on the ZCU104 board (Zynq UltraScale+ `xczu7ev-ffvc1156-2-e`) and reports area and timing:

```bash
scripts/fpga_eval/run_fpga_eval.sh LOW MEDIUM HIGH
scripts/fpga_eval/run_fpga_eval.sh LOW HIGH                     # subset
scripts/fpga_eval/run_fpga_eval.sh --report-only fpga_results/<run>
```

**Environment variables:**

- `VIVADO_SETTINGS`: the Vivado `settings64.sh` (default: Vivado 2022.2);
- `KEEP_DCP=0`: do not archive the routed checkpoints.

**Output.** `fpga_results/<date>/`, containing `REPORT.md` and the bitstreams.

**Run time.** One implementation per configuration: about 26 min for LOW, 28 min for MEDIUM and 100 min for HIGH.

To run the benchmark on the board after programming the bitstream:

```bash
make app PROJECT=SEAL_embedded_rvv TARGET=zcu104 ARCH=rv32imczve32x_zicsr
```

**Results and build commands of each configuration:** [docs/vector coprocessors/implementation/fpga/fpga_REPORT.md](docs/vector%20coprocessors/implementation/fpga/fpga_REPORT.md).

## ASIC synthesis

This step synthesizes X-HEEP + Vicuna with Synopsys Design Compiler in a 65-nm LP CMOS technology (worst-case corner), at several clock periods, and reports area and timing:

```bash
scripts/asic_eval/run_asic_eval.sh LOW MEDIUM HIGH
scripts/asic_eval/run_asic_eval.sh LOW MEDIUM                   # subset
ELAB_ONLY=1 scripts/asic_eval/run_asic_eval.sh LOW              # only check that the RTL elaborates
scripts/asic_eval/run_asic_eval.sh --report-only synth_reports/asic_results/<run>
```

For ASIC, the script also passes `VREG_TYPE=VREG_ASIC MUL_TYPE=MUL_GENERIC ASYNC_RESET=1` to the Vicuna configuration.

**Environment variables:**

- `PERIODS_VICUNA`: clock periods in ns (default `15 14.5 14 13.5 13`);
- `MAX_JOBS`, `MAX_JOBS_HIGH`: parallel compiles;
- `DC_CORES`: cores per Design Compiler run;
- `DC_INIT`: the script that puts `dc_shell-t` in `PATH`.

**Output.** `synth_reports/asic_results/<date>/`, containing `REPORT.md`, `results.json` and `results.csv`.

**Run time.** Five clock periods per configuration: about 40 min for LOW, 42 min for MEDIUM and 3.7 h for HIGH.
The Design Compiler scripts are in `scripts/synthesis/dc_shell/`.

**Results:** [docs/vector coprocessors/implementation/asic/asic_REPORT.md](docs/vector%20coprocessors/implementation/asic/asic_REPORT.md).
