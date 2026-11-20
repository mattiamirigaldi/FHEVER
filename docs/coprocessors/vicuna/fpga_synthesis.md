# Vicuna — FPGA Synthesis Flow

> **Note:** Sections marked `[PLACEHOLDER]` require measured/verified data that is not yet available. They must be filled in before publication.

This page lists the sequence used to configure Vicuna, generate the X-HEEP MCU, run the Verilator simulation with the vector extension, and take the design to an FPGA.

## 1. Configure Vicuna

Generate the Vicuna configuration package:

```bash
make config-vicuna
```

This produces the Vicuna configuration used by the subsequent `mcu-gen` step.

## 2. Generate the MCU

Generate X-HEEP with the CV32E40X host core and 16 memory banks:

```bash
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16
```

| Option | Value | Notes |
| --- | --- | --- |
| `CPU` | `cv32e40x` | Required — `cv32e40px` is **not** supported (XIF handshake mismatch) |
| `MEMORY_BANKS` | `16` | Memory configuration for the SEAL-embedded workload |

## 3. Verilator Simulation

Run the Verilator simulation with the CV-X-IF / vector extension enabled:

```bash
make verilator-sim JOBS=8 FUSESOC_PARAM="--X_EXT=1"
```

| Option | Value | Notes |
| --- | --- | --- |
| `JOBS` | `8` | Parallel build jobs (adjust to host) |
| `FUSESOC_PARAM` | `--X_EXT=1` | Enables the X-extension / CV-X-IF path; **required** for vector execution |

> The `--X_EXT=1` FuseSoC parameter is mandatory; without it the coprocessor path is not instantiated.

## 4. FPGA Synthesis

### Combinational loop fix

A **combinational loop between the core and the coprocessor** appears when the system is ported to an FPGA. It is resolved by adding **pipeline registers** that break the loop on the CV-X-IF interface (see [the integration page](integration_cvxif.md#hardware-modifications--breaking-the-combinatorial-loop)).

| Synthesis issue | Root cause | Fix |
| --- | --- | --- |
| Combinational loop core ↔ Vicuna | Direct XIF feed-through | Pipeline registers on issue/result |

### FPGA target flow

> `[PLACEHOLDER]` — insert the exact FPGA synthesis steps (Vivado/Quartus project or scripts, target part, clock constraint, programming step).

1. `[PLACEHOLDER]` — select/Patch the FPGA target.
2. `[PLACEHOLDER]` — run synthesis.
3. `[PLACEHOLDER]` — run implementation / place-and-route.
4. `[PLACEHOLDER]` — generate bitstream and program the board.

## 5. Resource Utilization

> `[PLACEHOLDER]` — fill in from the post-synthesis/implementation report.

| Resource | With Vicuna | Without Vicuna (baseline) | Notes |
| --- | --- | --- | --- |
| LUTs | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Flip-Flops (FFs) | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| DSPs | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Block RAM (BRAM) | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| Max frequency | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

## 6. On-board Validation

> `[PLACEHOLDER]` — record which SEAL-embedded test cases were run on the FPGA, for which polynomial degree `N`, and whether results matched simulation.

| Test | N | Result (pass/fail) | Notes |
| --- | --- | --- | --- |
| `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

## Related Documents

- [CV-X-IF integration](integration_cvxif.md)
- [RVV profiling](../../applications/seal-embedded/rvv_profiling.md)
