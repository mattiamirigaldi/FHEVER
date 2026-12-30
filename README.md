# FHEVER: Fully Homomorphic Encryption Vectorized for Embedded RISC-V

<!-- TODO: add the paper link and BibTeX entry once available. -->

This repository holds the open-source vectorized library and the RTL descriptions that accompany the article *FHEVER: Fully Homomorphic Encryption Vectorized for Embedded RISC-V*.

The work accelerates client-side **encryption** of [SEAL-Embedded](https://github.com/microsoft/SEAL-Embedded), the first homomorphic encryption library for embedded devices.
SEAL-Embedded implements the **RNS-CKKS** scheme.
We accelerate it with the RISC-V Vector (RVV) extension in its embedded **Zve32x** profile.

Two open-source vector units run the kernels, each integrated in the [X-HEEP](https://github.com/esl-epfl/x-heep) RISC-V microcontroller.


> All content of this repo is for academic research use only. It does not come with any support, warranty, or responsibility.

## Repository structure

The `main` branch contains the shared X-HEEP baseline. Each vector unit is on its own branch:

| Branch | Vector unit | Host core | Configurations in the paper |
| --- | --- | --- | --- |
| [`feat-antv`](https://github.com/mattiamirigaldi/FHEVER/tree/feat-antv) | [ANT-V](https://github.com/edge-group-polito/ANT-V): extends CVE2 with a Zve32x subset that reuses the scalar pipeline, with the vector register file mapped to system SRAM | CVE2 (CV32E20) | VLEN 2048 (the branch also supports VLEN 4096) |
| [`feat-vicuna`](https://github.com/mattiamirigaldi/FHEVER/tree/feat-vicuna) | [Vicuna](https://github.com/vproc/vicuna): decoupled Zve32x coprocessor, attached through the CORE-V eXtension Interface (CV-X-IF) | CV32E40X | LOW (VLEN 128), MEDIUM (VLEN 512), HIGH (VLEN 2048) |

Each branch provides:

- `sw/applications/SEAL_embedded_rvv/`: the RVV kernels and the scalar-vs-vector benchmark. Its README explains the method and how to run it.
- `scripts/seal_benchmark/`: scripts that rerun all the measurements.
- `docs/applications/seal-embedded/`: how SEAL-Embedded is integrated in X-HEEP, and the profile of the scalar library.
- `docs/vector coprocessors/`: RVV profiling results (`rvv_profiling.md`), and the FPGA and ASIC reports (`implementation/fpga/`, `implementation/asic/`).

To reproduce the results, check out a branch and follow the instructions in its documentation:

```bash
git checkout feat-antv     # or feat-vicuna
```

## Tools and versions

- Tested on Operating System: Ubuntu 24.10

#### Required Tools & Used Versions

| Tool | Version | Purpose | Installation Link |
| --- | --- | --- | --- |
| Conda | 24.9.2 | Python environment (`core-v-mini-mcu`) | [docs.conda.io](https://docs.conda.io/en/latest/miniconda.html) |
| Python | 3.8.20 | Scripting and build automation | Installed in the conda environment |
| pip | 24.2 | Python package manager | Included with Python |
| FuseSoC | fork `davideschiavone/fusesoc@ot` | Hardware build & IP management | `pip install -r python-requirements.txt` |
| Make | 4.3 | Build automation | Pre-installed on most systems |
| CMake | 3.30.3 | Firmware build | [cmake.org](https://cmake.org/download/) |
| RISC-V GCC | 13.2.0 (`riscv32-unknown-elf`) | Firmware compilation (`-march=rv32imczve32x_zicsr -O2`) | [riscv-gnu-toolchain](https://github.com/riscv-collab/riscv-gnu-toolchain) |
| Verilator | 4.210 | RTL simulation and cycle measurements | [verilator.org](https://verilator.org/guide/latest/install.html) |
| Verible | v0.0-3509-gc0a11ef3 | SystemVerilog formatting (run by `make mcu-gen`) | [chipsalliance/verible](https://github.com/chipsalliance/verible/releases) |
| Vivado | 2023.2 | FPGA implementation (ZCU104, `xczu7ev-ffvc1156-2-e`) | AMD (licensed) |
| Design Compiler | R-2020.09 | ASIC synthesis (65-nm LP CMOS) | Synopsys (licensed) |
| GTKWave | 3.3.120 | Waveform viewer | Optional [gtkwave.sourceforge.net](https://gtkwave.sourceforge.net/) |

#### Hardware IPs

| IP | Version | Source |
| --- | --- | --- |
| X-HEEP | based on tag `heepatia_chip` | [esl-epfl/x-heep](https://github.com/esl-epfl/x-heep) |
| ANT-V | `3747994` | [edge-group-polito/ANT-V](https://github.com/edge-group-polito/ANT-V) |
| Vicuna | `debfb03` | [vproc/vicuna](https://github.com/vproc/vicuna) |

## X-HEEP

The original X-HEEP README is in [docs/source/README.md](docs/source/README.md).
The full X-HEEP documentation is on [Read the Docs](https://x-heep.readthedocs.io/en/latest/index.html).
