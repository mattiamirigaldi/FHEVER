# FPGA Results: X-HEEP + Vicuna (LOW / MEDIUM / HIGH) vs. X-HEEP + CVE2-V

**How to read this report**

- **Configurations.** `LOW`, `MEDIUM` and `HIGH` are X-HEEP with the CV32E40X core and the Vicuna vector coprocessor (instance `v_core`), in three sizes (§4). `CVE2V` is the baseline: X-HEEP with the CVE2 core extended with vector instructions and no Vicuna.
- **Result stage.** `LOW`, `MEDIUM` and `CVE2V` were fully implemented. Their numbers are **post-route**: area after placement, timing after routing. `HIGH` does **not fit** the FPGA, so it has only **post-synthesis** area and no timing. Post-synthesis and post-route numbers are not directly comparable. §6 gives a post-synthesis comparison of all four configurations at the same stage.
- **Units.** Resource counts are absolute numbers of FPGA primitives: LUT = 6-input look-up table, FF = flip-flop, LUTRAM = LUT used as distributed RAM, DSP = DSP48E2 slice, BRAM36 = 36 Kb block RAM. Times are in ns and frequencies in MHz. Percentages say what they are a percentage of.
- **Notation.** `–` means not applicable or not available. `A_V` = area of the Vicuna instance (`v_core`), `A_SoC` = area of the whole design, `A_CVE2V` = area of the whole CVE2-V design.
- **Citable numbers** are in §1. All other sections show how they were obtained. The same data is in machine-readable form in `results.json` next to this file.

## 1. Key results

### 1.1 Area

Device: `xczu7ev-ffvc1156-2-e` (AMD Zynq UltraScale+ ZU7EV on the ZCU104 board), with 230,400 LUTs available.

| Config | Stage | Fits device | SoC LUTs | SoC FFs | SoC LUTRAM | SoC DSP | SoC BRAM36 | Vicuna LUTs | Vicuna FFs | Vicuna LUTRAM | Vicuna DSP | Vicuna % of SoC LUTs | CPU subsystem LUTs | CPU subsystem FFs |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| LOW | post-route | yes | 33,095 | 35,313 | 192 | 8 | 128 | 4,645 | 2,826 | 192 | 5 | 14.0% | 3,956 | 2,454 |
| MEDIUM | post-route | yes | 40,798 | 43,482 | 1,536 | 20 | 128 | 12,332 | 10,995 | 1,536 | 17 | 30.2% | 3,957 | 2,454 |
| HIGH | post-synthesis | no | 409,953 | 150,902 | 98,304 | 260 | – (see note) | 381,075 | 118,431 | 98,304 | 257 | 93.0% | 4,018 | 2,454 |
| CVE2V | post-route | yes | 29,349 | 32,312 | 0 | 4 | 128 | – | – | – | – | – | 4,837 | 2,408 |

_CPU subsystem: CV32E40X (scalar) for LOW, MEDIUM and HIGH; CVE2 with its vector extension for CVE2V. CVE2V has no Vicuna._

_Post-synthesis notes. (a) BRAM: the 16 SRAM banks are a Vivado IP core (`xilinx_mem_gen_8192`) synthesized separately, so post-synthesis reports do not count them. HIGH's generated package has the same SRAM configuration (16 banks, `MEM_SIZE = 0x80000`) as the others, so it is expected to use the same 128 BRAM36 after implementation. This is expected, not measured. (b) SoC LUT/FF counts at this stage also exclude the small amount of logic inside that IP and the clock wizard (the placer counted 249 more logic LUTs for HIGH than the synthesis report). (c) Post-synthesis LUTRAM counts are about twice the post-placement LUTRAM counts (one LUT per `RAMD32` primitive before placement, two per LUT after; §6). So HIGH's LUTRAM figure is not directly comparable with LOW's and MEDIUM's._

_HIGH Vicuna area includes logic that synthesis moved out of the `v_core` hierarchy to the top level: 9,411 LUTs, 11,393 FFs, 256 DSPs (the DSP-mapped multipliers of the `VMUL` unit and their registers; identified by cell name, §7). The `v_core` instance alone reports 371,664 LUTs, 107,038 FFs, 1 DSP._

HIGH did not fit. Placement stopped on the over-utilization check (LUT as Logic: requires 309,652, available 230,400 (134%); Slice LUTs: requires 410,202, available 230,400 (178%)).

### 1.2 Timing (post-route; system clock constrained to 66.66 ns = 15.0 MHz)

| Config | Estimated f_max (MHz) | Critical-path minimum period T_min (ns) | Setup slack at 15 MHz (ns) | Hold slack (ns) | Logic levels | Subsystems on the critical path |
|---|---|---|---|---|---|---|
| LOW | 44.1 | 22.666 | 43.994 | 0.010 | 45 | peripheral_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → v_core → cpu_subsystem_i → v_core |
| MEDIUM | 40.3 | 24.843 | 41.817 | 0.010 | 48 | peripheral_subsystem_i → ao_peripheral_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → v_core → cpu_subsystem_i → v_core |
| HIGH | – (not implemented) | – | – | – | – | – |
| CVE2V | 32.1 | 31.159 | 35.501 | 0.010 | 50 | peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → system_bus_i → memory_subsystem_i |

_f_max is a SoC-level estimate taken from the post-route netlist at the 15 MHz constraint (method in §8). It is set by the slowest register-to-register path in the whole SoC, which is not necessarily inside the vector unit; the last column shows where that path runs. All implemented designs meet setup and hold timing in the system clock domain at 15 MHz. The design-wide timing summary still reports failures, but only on the unconstrained JTAG clock crossings (§8.3)._

## 2. Run status and provenance

| Config | Result | Source revision | Build time (min) | Notes |
|---|---|---|---|---|
| LOW | complete (post-route) | `b71029e` + uncommitted changes (diff sha256 `69733bb09a29`) | 26 |  |
| MEDIUM | complete (post-route) | `b71029e` + uncommitted changes (diff sha256 `69733bb09a29`) | 33 |  |
| HIGH | post-synthesis only: does not fit the device | `b71029e` + uncommitted changes (diff sha256 `69733bb09a29`) | 50 | Does not fit xczu7ev: placement aborted (LUT over-utilization). VMEM_W=32 instead of the requested 512 (XIF_MEM_W fixed to 32). |
| CVE2V | complete (post-route) | `25e4369` (exact commit, no local changes) | 23 | commit 25e4369 (tmp-vectorized-seal) Verified 2026-11-20: worktree identical to commit 25e4369 (no tracked changes; generated sources date from this build). The earlier dirty flag was taken before make mcu-gen and reflected files left by an aborted earlier run. |

LOW, MEDIUM and HIGH were built from the `feat-vicuna` working tree. The Vicuna integration in `core_v_mini_mcu.sv.tpl` is not committed yet; the full diff is saved as `main_tree_vs_<rev>.patch` in the results folder. CVE2V was built in a separate git worktree at commit `25e4369`, the tip of branch `tmp-vectorized-seal`.

## 3. Experimental setup

- **Tool:** AMD Vivado 2022.2. The project is generated by FuseSoC (`make vivado-fpga FPGA_BOARD=zcu104`) and uses the default synthesis and implementation strategies (`Vivado Synthesis Defaults`, `Vivado Implementation Defaults`), with no design-specific directives.
- **Device:** `xczu7ev-ffvc1156-2-e`, an AMD Zynq UltraScale+ MPSoC ZU7EV, speed grade -2, on the ZCU104 board. Only the programmable logic is used.
- **Clock constraint:** the system clock is generated by an MMCM (`clk_out1_xilinx_clk_wizard_clk_wiz_0_0`) with a period of 66.660 ns (15.00 MHz). The JTAG (10 MHz) and SPI-slave (62.5 MHz) clocks are also constrained.
- **SoC:** X-HEEP (`configs/seal_embedded.hjson`) with 16 SRAM banks and `MEM_SIZE = 32'h00080000` (512 KiB) of on-chip SRAM, implemented as 128 BRAM36. The bus is one-to-M, and the peripheral set is the standard X-HEEP one. This configuration is the same in all four builds. Because CVE2V comes from a different source revision, the shared subsystems still differ slightly between builds (under 0.5% in LUTs, e.g. `ao_peripheral_subsystem_i` 11,984 vs 12,038; §7).
- **Data sources:** post-route results come from the routed checkpoint (`*_routed.dcp`), using `report_utilization` (post-placement counts) and `get_timing_paths` (slow process corner). Post-synthesis results come from the synthesis checkpoint and from Vivado's `*_utilization_synth.rpt`.

## 4. Configurations

### 4.1 Build commands

**LOW**: Vicuna LOW: compact preset (1 pipeline), VLEN=64, CV32E40X host with X-IF

```sh
make clean-all
make config-vicuna VPROC_CONFIG=compact VREG_W=64 VPORT_POLICY=some TARGET_TECH=fpga
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=compact VREG_W=64 VPORT_POLICY=some TARGET_TECH=fpga
make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1
```

**MEDIUM**: Vicuna MEDIUM: dual preset (2 pipelines), VLEN=512, VPORT_POLICY=few, CV32E40X host with X-IF

```sh
make clean-all
make config-vicuna VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=fpga
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=fpga
make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1
```

**HIGH**: Vicuna HIGH: triple preset (3 pipelines), VLEN=4096, VMEM_W=32, CV32E40X host with X-IF

```sh
make clean-all
make config-vicuna VPROC_CONFIG=triple VREG_W=4096 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=fpga
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=triple VREG_W=4096 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=fpga
make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1
```

**CVE2V**: Baseline: CVE2 with vector extension (cve2_xif_wrapper, RV32VX=1, VLEN=2048), no Vicuna

```sh
make clean-all
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 VLEN=2048 RV32VX=1
make vivado-fpga FPGA_BOARD=zcu104
```

### 4.2 Vicuna parameters

The first four rows are the inputs to `make config-vicuna`. The remaining rows are copied from the generated `vproc_config.sv` package that was synthesized, plus the parameters set on the `vproc_core` instance in `core_v_mini_mcu.sv.tpl`. Vicuna units: VLSU = load/store, VALU = integer ALU, VMUL = multiplier, VSLD = slide, VELEM = element/permutation.

| Parameter | LOW | MEDIUM | HIGH |
|---|---|---|---|
| `VPROC_CONFIG` (preset) | `compact` | `dual` | `triple` |
| `VREG_W` (input) | 64 | 512 | 4096 |
| `VMEM_W` (input) | 32 (default) | 32 (default) | 32 |
| `VPORT_POLICY` (input) | `some` | `few` | `some` |
| Vector register length VLEN = `VREG_W` (bits) | 64 | 512 | 4096 |
| Vector register file size (32 × VLEN, bits) | 2,048 | 16,384 | 131,072 |
| `VREG_TYPE` | VREG_GENERIC | VREG_GENERIC | VREG_GENERIC |
| Register-file read ports (`VPORT_RD_CNT`) | 3 | 3 | 5 |
| Register-file write ports (`VPORT_WR_CNT`) | 1 | 1 | 2 |
| Number of pipelines (`PIPE_CNT`) | 1 | 2 | 3 |
| Pipeline datapath widths, bits (`PIPE_W`) | `'{32}` | `'{32, 128}` | `'{32, 2048, 2048}` |
| Units per pipeline | pipe0: VLSU, VALU, VMUL, VSLD, VELEM | pipe0: VLSU, VALU, VELEM<br>pipe1: VMUL, VSLD | pipe0: VLSU<br>pipe1: VALU, VELEM<br>pipe2: VMUL, VSLD |
| Read ports / write port per pipeline | pipe0: 2 read, write port 0 | pipe0: 1 read, write port 0<br>pipe1: 1 read, write port 0 | pipe0: 1 read, write port 0<br>pipe1: 1 read, write port 0<br>pipe2: 2 read, write port 1 |
| `PIPE_VPORT_CNT` | `'{2}` | `'{1, 1}` | `'{1, 1, 2}` |
| `PIPE_VPORT_IDX` | `'{1}` | `'{1, 2}` | `'{1, 2, 3}` |
| `PIPE_VPORT_WR` | `'{0}` | `'{0, 0}` | `'{0, 0, 1}` |
| `VLSU_QUEUE_SZ` | 4 | 4 | 4 |
| `VLSU_FLAGS` | `'0` | `'0` | `'0` |
| `MUL_TYPE` | `MUL_GENERIC` | `MUL_GENERIC` | `MUL_GENERIC` |
| `INSTR_QUEUE_SZ` | 2 | 2 | 2 |
| `BUF_FLAGS` | `(BUF_FLAGS_W'(1) << BUF_DEQUEUE) \| (BUF_FLAGS_W'(1) << BUF_VREG_PEND)` | `(BUF_FLAGS_W'(1) << BUF_DEQUEUE) \| (BUF_FLAGS_W'(1) << BUF_VREG_PEND)` | `(BUF_FLAGS_W'(1) << BUF_DEQUEUE) \| (BUF_FLAGS_W'(1) << BUF_VREG_PEND)` |
| Memory interface `XIF_MEM_W` (bits) / `XIF_ID_W` | 32 / 4 | 32 / 4 | 32 / 4 |
| Host CPU / X-IF | CV32E40X, `X_EXT=1` | CV32E40X, `X_EXT=1` | CV32E40X, `X_EXT=1` |

**Cross-check against synthesis.** Parameter values Vivado reports elaborating (`Parameter … bound to` in the synthesis log), one line per distinct pipeline parameterization. `UNITS` is a bit mask written MSB→LSB as VELEM, VSLD, VMUL, VALU, VLSU. `MAX_OP_W` is the pipeline operand width in bits.

| Config | `vproc_core.XIF_MEM_W` | Pipelines as synthesized |
|---|---|---|
| LOW | 32 | VREG_W=64, UNITS=11111, MAX_OP_W=32, VPORT_CNT=2 |
| MEDIUM | 32 | VREG_W=512, UNITS=10011, MAX_OP_W=32, VPORT_CNT=1<br>VREG_W=512, UNITS=01100, MAX_OP_W=128, VPORT_CNT=1 |
| HIGH | 32 | VREG_W=4096, UNITS=00001, MAX_OP_W=32, VPORT_CNT=1<br>VREG_W=4096, UNITS=10010, MAX_OP_W=2048, VPORT_CNT=1<br>VREG_W=4096, UNITS=01100, MAX_OP_W=2048, VPORT_CNT=2 |

### 4.3 CVE2-V baseline parameters

- Source: commit `25e4369`, the tip of branch `tmp-vectorized-seal`. It is the last revision that contains the vector-extended CVE2 (`cve2_xif_wrapper`, `RV32VX`), which commit `737bf9b` ("reverted back cve2") later removed. This revision contains no Vicuna RTL, and the routed netlist contains no Vicuna cells (checked).
- `CpuType = cv32e20`, `RV32VX = 1'b1`, `VLEN = 2048` bits.
- CVE2-V keeps its vector registers **in the SoC SRAM** (memory-mapped at `VRF_START_ADDR = 0x70000`), so it has no dedicated register-file logic; that storage is part of the 128 BRAM36 that all four designs share. Vicuna has a dedicated 32 × VLEN register file in LUTRAM.

## 5. Area, post-route (whole design)

Post-placement `report_utilization` of the whole design. Percentages are of device capacity.

| Resource | Available | LOW | MEDIUM | CVE2V |
|---|---|---|---|---|
| LUTs (total) | 230,400 | 33,095 (14.36%) | 40,798 (17.71%) | 29,349 (12.74%) |
| LUTs used as logic | 230,400 | 32,796 (14.23%) | 39,131 (16.98%) | 29,349 (12.74%) |
| LUTs used as distributed RAM (LUTRAM) | – | 192 | 1,536 | 0 |
| LUTs used as shift registers | – | 107 | 131 | 0 |
| Flip-flops | 460,800 | 35,313 (7.66%) | 43,482 (9.44%) | 32,312 (7.01%) |
| CARRY8 | 28,800 | 751 (2.61%) | 771 (2.68%) | 653 (2.27%) |
| F7 muxes | 115,200 | 2,423 (2.10%) | 2,422 (2.10%) | 2,364 (2.05%) |
| F8 muxes | 57,600 | 1,005 (1.74%) | 1,003 (1.74%) | 966 (1.68%) |
| Occupied CLBs | 28,800 | 7,916 (27.49%) | 9,793 (34.00%) | 7,006 (24.33%) |
| BRAM36 | 312 | 128 (41.03%) | 128 (41.03%) | 128 (41.03%) |
| URAM | 96 | 0 (0.00%) | 0 (0.00%) | 0 (0.00%) |
| DSP48E2 | 1,728 | 8 (0.46%) | 20 (1.16%) | 4 (0.23%) |

_Post-placement LUT totals include LUT combining (two small functions packed into one 6-input LUT), so in the hierarchical tables a parent's LUT count can be slightly lower than the sum of its children._

## 6. Area, post-synthesis (all configurations at the same stage)

Vivado's post-synthesis utilization report (`*_utilization_synth.rpt`) for the whole design. This is the only stage reached by **all four** configurations, so use this table to compare HIGH with the others. Post-synthesis counts are estimates: they do not include LUT combining or placement optimizations, so they differ slightly from the post-route counts in §5. Percentages are of device capacity; a value above 100% means the design does not fit.

| Resource | Available | LOW | MEDIUM | HIGH | CVE2V |
|---|---|---|---|---|---|
| LUTs (total) | 230,400 | 33,731 (14.64%) | 42,813 (18.58%) | 409,953 (177.93%) | 29,695 (12.89%) |
| LUTs used as logic | 230,400 | 33,213 (14.42%) | 39,582 (17.18%) | 309,403 (134.29%) | 29,695 (12.89%) |
| LUTRAM | – | 384 | 3,072 | 98,304 | 0 |
| Shift-register LUTs | – | 134 | 159 | 2,246 | 0 |
| Flip-flops | 460,800 | 35,292 (7.66%) | 43,457 (9.43%) | 150,902 (32.75%) | 32,295 (7.01%) |
| CARRY8 | 28,800 | 751 (2.61%) | 771 (2.68%) | 1,951 (6.77%) | 653 (2.27%) |
| BRAM36 | 312 | 0 (0.00%) | 0 (0.00%) | 0 (0.00%) | 0 (0.00%) |
| DSP48E2 | 1,728 | 8 (0.46%) | 20 (1.16%) | 260 (15.05%) | 4 (0.23%) |

_BRAM36 is 0 for every configuration because the SRAM banks (`xilinx_mem_gen_8192` IP, 16 instances) and the clock wizard are synthesized separately and appear as black boxes in this report; after implementation each design uses 128 BRAM36 for the SRAM (§5). The LUT/FF counts here likewise exclude the small amount of logic inside those IP cores, for all four configurations equally._

**Why HIGH does not fit.** Placement stopped on the over-utilization check:

- LUT as Logic: requires 309,652, available 230,400 (134.4% of the device)
- Slice LUTs: requires 410,202, available 230,400 (178.0% of the device)

The deciding overflow is **logic LUTs** (134% of the device). It comes mainly from the wide pipelines: pipe1 is 2048 bits wide (VALU, VELEM), pipe2 is 2048 bits wide (VMUL, VSLD), against 32 bits in LOW and 32 and 128 bits in MEDIUM. In HIGH, pipe1 alone takes about 148k LUTs, of which the 2048-bit ALU is about 99k (§7.3). The vector register file adds 98,304 post-synthesis LUTRAM: Vivado's RAM-inference table lists 12 instances of 32 × 4096 bits (`VREG_TYPE = VREG_GENERIC`, 5 read and 2 write ports), each built from 4096 `RAM32X1D` (two `RAMD32` primitives each). Post-synthesis reports count one LUT per `RAMD32`; placement packs two `RAMD32` into one LUT. LOW and MEDIUM show exactly this 2:1 ratio (384 → 192 and 3,072 → 1,536). HIGH's register file would therefore need about 49,152 LUTRAM after placement (an estimate; HIGH was not placed), well within the 101,760 LUTRAM-capable LUTs. The register file does not, by itself, prevent the fit.

## 7. Area breakdown by block

Hierarchical `report_utilization`. Columns are absolute counts. `% SoC LUT` / `% SoC FF` are the block's share of the whole design. The rows below `SoC total` list every block of the design, so they add up to the total, except that LUT combining can make the total a few LUTs lower than the sum.

### 7.1 LOW (post-route)

| Block | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % SoC LUT | % SoC FF |
|---|---|---|---|---|---|---|---|---|---|
| SoC total | 33,095 | 32,796 | 192 | 107 | 35,313 | 128 | 8 | 100.0% | 100.0% |
| cpu_subsystem_i | 3,956 | 3,956 | 0 | 0 | 2,454 | 0 | 3 | 12.0% | 6.9% |
| v_core (Vicuna) | 4,645 | 4,346 | 192 | 107 | 2,826 | 0 | 5 | 14.0% | 8.0% |
| memory_subsystem_i | 432 | 432 | 0 | 0 | 17 | 128 | 0 | 1.3% | 0.0% |
| ao_peripheral_subsystem_i | 11,984 | 11,984 | 0 | 0 | 12,371 | 0 | 0 | 36.2% | 35.0% |
| peripheral_subsystem_i | 8,869 | 8,869 | 0 | 0 | 14,618 | 0 | 0 | 26.8% | 41.4% |
| debug_subsystem_i | 1,916 | 1,916 | 0 | 0 | 2,802 | 0 | 0 | 5.8% | 7.9% |
| system_bus_i | 1,234 | 1,234 | 0 | 0 | 42 | 0 | 0 | 3.7% | 0.1% |
| core_v_mini_mcu_i own logic (Vicuna builds: X-IF issue buffer) | 0 | 0 | 0 | 0 | 134 | 0 | 0 | 0.0% | 0.4% |
| pad_control_i | 25 | 25 | 0 | 0 | 18 | 0 | 0 | 0.1% | 0.1% |
| pad_ring_i | 49 | 49 | 0 | 0 | 0 | 0 | 0 | 0.1% | 0.0% |
| rstgen_i | 6 | 6 | 0 | 0 | 4 | 0 | 0 | 0.0% | 0.0% |
| FPGA wrapper own logic | 2 | 2 | 0 | 0 | 27 | 0 | 0 | 0.0% | 0.1% |

Vicuna internal breakdown for LOW. Paths are relative to `v_core`: `pipeN` is vector pipeline N; `unpack` reads operands from the register file; `unit_mux` contains the functional units (`lsu`, `alu`, `mul`, `sld`, `elem`); `pack` writes results back; `[own logic]` is logic not inside any child block. Shown: blocks down to the functional units, except blocks with less than 0.5% of Vicuna's LUTs and FFs.

| Block (path in v_core) | Module | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % of v_core LUTs |
|---|---|---|---|---|---|---|---|---|---|
| v_core (total) | vproc_core | 4,645 | 4,346 | 192 | 107 | 2,826 | 0 | 5 | 100.0% |
| v_core [own logic] | vproc_core | 341 | 341 | 0 | 0 | 345 | 0 | 0 | 7.3% |
| dispatcher | vproc_dispatcher | 50 | 50 | 0 | 0 | 32 | 0 | 0 | 1.1% |
| pipe0 | vproc_pipeline_wrapper | 3,480 | 3,373 | 0 | 107 | 2,177 | 0 | 5 | 74.9% |
| pipe0 [own logic] | vproc_pipeline | 247 | 247 | 0 | 0 | 238 | 0 | 0 | 5.3% |
| pipe0/pack | vproc_vregpack | 129 | 129 | 0 | 0 | 104 | 0 | 0 | 2.8% |
| pipe0/unit_mux | vproc_unit_mux | 1,694 | 1,694 | 0 | 0 | 1,137 | 0 | 5 | 36.5% |
| pipe0/unit_mux/lsu | vproc_lsu | 113 | 113 | 0 | 0 | 263 | 0 | 1 | 2.4% |
| pipe0/unit_mux/alu | vproc_alu | 796 | 796 | 0 | 0 | 354 | 0 | 0 | 17.1% |
| pipe0/unit_mux/mul | vproc_mul | 322 | 322 | 0 | 0 | 245 | 0 | 4 | 6.9% |
| pipe0/unit_mux/sld | vproc_sld | 47 | 47 | 0 | 0 | 149 | 0 | 0 | 1.0% |
| pipe0/unit_mux [own logic] | vproc_unit_wrapper | 0 | 0 | 0 | 0 | 21 | 0 | 0 | 0.0% |
| pipe0/unit_mux/elem | vproc_elem | 83 | 83 | 0 | 0 | 88 | 0 | 0 | 1.8% |
| pipe0/unit_mux/unit_queue | vproc_queue | 333 | 333 | 0 | 0 | 17 | 0 | 0 | 7.2% |
| pipe0/unpack | vproc_vregunpack | 1,420 | 1,313 | 0 | 107 | 698 | 0 | 0 | 30.6% |
| instr_queue | vproc_queue | 170 | 170 | 0 | 0 | 237 | 0 | 0 | 3.7% |
| result_if | vproc_result | 418 | 418 | 0 | 0 | 35 | 0 | 0 | 9.0% |
| vregfile | vproc_vregfile | 192 | 0 | 192 | 0 | 0 | 0 | 0 | 4.1% |

### 7.2 MEDIUM (post-route)

| Block | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % SoC LUT | % SoC FF |
|---|---|---|---|---|---|---|---|---|---|
| SoC total | 40,798 | 39,131 | 1,536 | 131 | 43,482 | 128 | 20 | 100.0% | 100.0% |
| cpu_subsystem_i | 3,957 | 3,957 | 0 | 0 | 2,454 | 0 | 3 | 9.7% | 5.6% |
| v_core (Vicuna) | 12,332 | 10,665 | 1,536 | 131 | 10,995 | 0 | 17 | 30.2% | 25.3% |
| memory_subsystem_i | 432 | 432 | 0 | 0 | 17 | 128 | 0 | 1.1% | 0.0% |
| ao_peripheral_subsystem_i | 11,980 | 11,980 | 0 | 0 | 12,371 | 0 | 0 | 29.4% | 28.5% |
| peripheral_subsystem_i | 8,876 | 8,876 | 0 | 0 | 14,618 | 0 | 0 | 21.8% | 33.6% |
| debug_subsystem_i | 1,919 | 1,919 | 0 | 0 | 2,802 | 0 | 0 | 4.7% | 6.4% |
| system_bus_i | 1,234 | 1,234 | 0 | 0 | 42 | 0 | 0 | 3.0% | 0.1% |
| core_v_mini_mcu_i own logic (Vicuna builds: X-IF issue buffer) | 0 | 0 | 0 | 0 | 134 | 0 | 0 | 0.0% | 0.3% |
| pad_control_i | 25 | 25 | 0 | 0 | 18 | 0 | 0 | 0.1% | 0.0% |
| pad_ring_i | 50 | 50 | 0 | 0 | 0 | 0 | 0 | 0.1% | 0.0% |
| rstgen_i | 9 | 9 | 0 | 0 | 4 | 0 | 0 | 0.0% | 0.0% |
| FPGA wrapper own logic | 2 | 2 | 0 | 0 | 27 | 0 | 0 | 0.0% | 0.1% |

Vicuna internal breakdown for MEDIUM. Paths are relative to `v_core`: `pipeN` is vector pipeline N; `unpack` reads operands from the register file; `unit_mux` contains the functional units (`lsu`, `alu`, `mul`, `sld`, `elem`); `pack` writes results back; `[own logic]` is logic not inside any child block. Shown: blocks down to the functional units, except blocks with less than 0.5% of Vicuna's LUTs and FFs.

| Block (path in v_core) | Module | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % of v_core LUTs |
|---|---|---|---|---|---|---|---|---|---|
| v_core (total) | vproc_core | 12,332 | 10,665 | 1,536 | 131 | 10,995 | 0 | 17 | 100.0% |
| v_core [own logic] | vproc_core | 341 | 341 | 0 | 0 | 488 | 0 | 0 | 2.8% |
| pipe0 | vproc_pipeline_wrapper | 5,157 | 5,088 | 0 | 69 | 5,077 | 0 | 1 | 41.8% |
| pipe0 [own logic] | vproc_pipeline | 628 | 628 | 0 | 0 | 271 | 0 | 0 | 5.1% |
| pipe0/pack | vproc_vregpack | 393 | 393 | 0 | 0 | 680 | 0 | 0 | 3.2% |
| pipe0/unit_mux | vproc_unit_mux | 1,380 | 1,380 | 0 | 0 | 746 | 0 | 1 | 11.2% |
| pipe0/unit_mux/lsu | vproc_lsu | 122 | 122 | 0 | 0 | 263 | 0 | 1 | 1.0% |
| pipe0/unit_mux/alu | vproc_alu | 793 | 793 | 0 | 0 | 354 | 0 | 0 | 6.4% |
| pipe0/unit_mux/elem | vproc_elem | 231 | 231 | 0 | 0 | 88 | 0 | 0 | 1.9% |
| pipe0/unit_mux/unit_queue | vproc_queue__parameterized2_79 | 238 | 238 | 0 | 0 | 17 | 0 | 0 | 1.9% |
| pipe0/unpack | vproc_vregunpack | 2,764 | 2,695 | 0 | 69 | 3,380 | 0 | 0 | 22.4% |
| pipe1 | vproc_pipeline_wrapper | 4,713 | 4,651 | 0 | 62 | 5,118 | 0 | 16 | 38.2% |
| pipe1 [own logic] | vproc_pipeline_wrapper | 354 | 354 | 0 | 0 | 153 | 0 | 0 | 2.9% |
| pipe1/pack | vproc_vregpack | 681 | 681 | 0 | 0 | 588 | 0 | 0 | 5.5% |
| pipe1/unit_mux | vproc_unit_mux | 1,884 | 1,884 | 0 | 0 | 1,259 | 0 | 16 | 15.3% |
| pipe1/unit_mux/mul | vproc_mul | 1,329 | 1,329 | 0 | 0 | 773 | 0 | 16 | 10.8% |
| pipe1/unit_mux/sld | vproc_sld | 397 | 397 | 0 | 0 | 469 | 0 | 0 | 3.2% |
| pipe1/unit_mux/unit_queue | vproc_queue | 160 | 160 | 0 | 0 | 17 | 0 | 0 | 1.3% |
| pipe1/unpack | vproc_vregunpack | 1,799 | 1,737 | 0 | 62 | 3,118 | 0 | 0 | 14.6% |
| instr_queue | vproc_queue | 183 | 183 | 0 | 0 | 243 | 0 | 0 | 1.5% |
| result_if | vproc_result | 390 | 390 | 0 | 0 | 37 | 0 | 0 | 3.2% |
| vregfile | vproc_vregfile | 1,536 | 0 | 1,536 | 0 | 0 | 0 | 0 | 12.5% |

### 7.3 HIGH (post-synthesis)

| Block | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % SoC LUT | % SoC FF |
|---|---|---|---|---|---|---|---|---|---|
| SoC total | 409,953 | 309,403 | 98,304 | 2,246 | 150,902 | 0 | 260 | 100.0% | 100.0% |
| cpu_subsystem_i | 4,018 | 4,018 | 0 | 0 | 2,454 | 0 | 3 | 1.0% | 1.6% |
| v_core (Vicuna) | 371,664 | 271,114 | 98,304 | 2,246 | 107,038 | 0 | 1 | 90.7% | 70.9% |
| memory_subsystem_i | 160 | 160 | 0 | 0 | 1 | 0 | 0 | 0.0% | 0.0% |
| ao_peripheral_subsystem_i | 12,209 | 12,209 | 0 | 0 | 12,371 | 0 | 0 | 3.0% | 8.2% |
| peripheral_subsystem_i | 9,105 | 9,105 | 0 | 0 | 14,618 | 0 | 0 | 2.2% | 9.7% |
| debug_subsystem_i | 1,974 | 1,974 | 0 | 0 | 2,802 | 0 | 0 | 0.5% | 1.9% |
| system_bus_i | 1,240 | 1,240 | 0 | 0 | 42 | 0 | 0 | 0.3% | 0.0% |
| core_v_mini_mcu_i own logic (Vicuna builds: X-IF issue buffer) | 0 | 0 | 0 | 0 | 134 | 0 | 0 | 0.0% | 0.1% |
| pad_control_i | 25 | 25 | 0 | 0 | 18 | 0 | 0 | 0.0% | 0.0% |
| pad_ring_i | 53 | 53 | 0 | 0 | 0 | 0 | 0 | 0.0% | 0.0% |
| rstgen_i | 93 | 93 | 0 | 0 | 4 | 0 | 0 | 0.0% | 0.0% |
| FPGA wrapper own logic (excluding the re-parented Vicuna logic listed below) | 2 | 2 | 0 | 0 | 27 | 0 | 0 | 0.0% | 0.0% |
| Vicuna logic re-parented to top level by synthesis | 9,411 | 9,411 | 0 | 0 | 11,393 | 0 | 256 | 2.3% | 7.5% |
| Vicuna total (v_core + re-parented) | 381,075 | 280,525 | 98,304 | 2,246 | 118,431 | 0 | 257 | 93.0% | 78.5% |

_Synthesis moved part of Vicuna's multiplier logic out of the `v_core` hierarchy to the top level of the design. The top level's own logic is 9,413 LUTs here, against 2 LUTs and 27 FFs (an LED counter) in the routed designs. The excess cells are named `genblk1[*].unit`, `genblk5[*].mul_block` and `result_q[*]`, which are Vicuna's unit, multiplier and result-register names (`result_q` exists only in Vicuna's RTL). They are therefore attributed to Vicuna. The list of top-level cells is in `HIGH/metrics/toplevel_cells_SYNTH.txt`._

Vicuna internal breakdown for HIGH. Paths are relative to `v_core`: `pipeN` is vector pipeline N; `unpack` reads operands from the register file; `unit_mux` contains the functional units (`lsu`, `alu`, `mul`, `sld`, `elem`); `pack` writes results back; `[own logic]` is logic not inside any child block. Shown: blocks down to the functional units, except blocks with less than 0.5% of Vicuna's LUTs and FFs.

| Block (path in v_core) | Module | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % of v_core LUTs |
|---|---|---|---|---|---|---|---|---|---|
| v_core (total) | vproc_core | 371,664 | 271,114 | 98,304 | 2,246 | 107,038 | 0 | 1 | 100.0% |
| v_core [own logic] | vproc_core | 433 | 433 | 0 | 0 | 567 | 0 | 0 | 0.1% |
| pipe0 | vproc_pipeline_wrapper | 28,573 | 28,510 | 0 | 63 | 21,815 | 0 | 1 | 7.7% |
| pipe0/pack | vproc_vregpack | 4,687 | 4,687 | 0 | 0 | 4,620 | 0 | 0 | 1.3% |
| pipe0/unit_mux | vproc_unit_mux | 4,428 | 4,428 | 0 | 0 | 311 | 0 | 1 | 1.2% |
| pipe0/unit_mux/lsu | vproc_lsu | 4,304 | 4,304 | 0 | 0 | 294 | 0 | 1 | 1.2% |
| pipe0/unpack | vproc_vregunpack | 18,892 | 18,829 | 0 | 63 | 16,698 | 0 | 0 | 5.1% |
| pipe1 | vproc_pipeline_wrapper | 147,881 | 145,777 | 0 | 2,104 | 49,501 | 0 | 0 | 39.8% |
| pipe1/pack | vproc_vregpack | 6,642 | 6,642 | 0 | 0 | 5,152 | 0 | 0 | 1.8% |
| pipe1/unit_mux | vproc_unit_mux | 106,195 | 106,195 | 0 | 0 | 16,985 | 0 | 0 | 28.6% |
| pipe1/unit_mux [own logic] | vproc_unit_wrapper | 4,113 | 4,113 | 0 | 0 | 27 | 0 | 0 | 1.1% |
| pipe1/unit_mux/alu | vproc_alu | 99,187 | 99,187 | 0 | 0 | 16,853 | 0 | 0 | 26.7% |
| pipe1/unit_mux/elem | vproc_elem | 185 | 185 | 0 | 0 | 88 | 0 | 0 | 0.0% |
| pipe1/unit_mux/unit_queue | vproc_queue__parameterized2_64 | 2,710 | 2,710 | 0 | 0 | 17 | 0 | 0 | 0.7% |
| pipe1/unpack | vproc_vregunpack | 34,873 | 32,769 | 0 | 2,104 | 27,166 | 0 | 0 | 9.4% |
| pipe2 | vproc_pipeline_wrapper | 71,789 | 71,710 | 0 | 79 | 34,834 | 0 | 0 | 19.3% |
| pipe2/pack | vproc_vregpack | 4,717 | 4,717 | 0 | 0 | 4,620 | 0 | 0 | 1.3% |
| pipe2/unit_mux | vproc_unit_mux | 53,811 | 53,811 | 0 | 0 | 7,154 | 0 | 0 | 14.5% |
| pipe2/unit_mux/mul | vproc_mul | 11,879 | 11,879 | 0 | 0 | 0 | 0 | 0 | 3.2% |
| pipe2/unit_mux [own logic] | vproc_unit_wrapper | 18,146 | 18,146 | 0 | 0 | 0 | 0 | 0 | 4.9% |
| pipe2/unit_mux/sld | vproc_sld | 21,454 | 21,454 | 0 | 0 | 7,137 | 0 | 0 | 5.8% |
| pipe2/unit_mux/unit_queue | vproc_queue | 2,332 | 2,332 | 0 | 0 | 17 | 0 | 0 | 0.6% |
| pipe2/unpack | vproc_vregunpack | 12,965 | 12,886 | 0 | 79 | 22,903 | 0 | 0 | 3.5% |
| vregfile | vproc_vregfile | 122,369 | 24,065 | 98,304 | 0 | 0 | 0 | 0 | 32.9% |
| (VMUL multipliers re-parented to top level; not included in v_core (total)) | – | 9,411 | 9,411 | 0 | 0 | 11,393 | 0 | 256 | – |

### 7.4 CVE2V (post-route)

| Block | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % SoC LUT | % SoC FF |
|---|---|---|---|---|---|---|---|---|---|
| SoC total | 29,349 | 29,349 | 0 | 0 | 32,312 | 128 | 4 | 100.0% | 100.0% |
| cpu_subsystem_i | 4,837 | 4,837 | 0 | 0 | 2,408 | 0 | 4 | 16.5% | 7.5% |
| memory_subsystem_i | 432 | 432 | 0 | 0 | 17 | 128 | 0 | 1.5% | 0.1% |
| ao_peripheral_subsystem_i | 12,038 | 12,038 | 0 | 0 | 12,372 | 0 | 0 | 41.0% | 38.3% |
| peripheral_subsystem_i | 8,867 | 8,867 | 0 | 0 | 14,620 | 0 | 0 | 30.2% | 45.2% |
| debug_subsystem_i | 1,918 | 1,918 | 0 | 0 | 2,803 | 0 | 0 | 6.5% | 8.7% |
| system_bus_i | 1,204 | 1,204 | 0 | 0 | 43 | 0 | 0 | 4.1% | 0.1% |
| pad_control_i | 25 | 25 | 0 | 0 | 18 | 0 | 0 | 0.1% | 0.1% |
| pad_ring_i | 51 | 51 | 0 | 0 | 0 | 0 | 0 | 0.2% | 0.0% |
| rstgen_i | 2 | 2 | 0 | 0 | 4 | 0 | 0 | 0.0% | 0.0% |
| FPGA wrapper own logic | 2 | 2 | 0 | 0 | 27 | 0 | 0 | 0.0% | 0.1% |

### 7.5 Vicuna overhead summary

Definitions: `A_V` = Vicuna instance (`v_core`), plus, for post-synthesis results, the Vicuna logic re-parented to the top level (§7); `A_SoC` = whole design; `A_SoC − A_V` = the same SoC with Vicuna's instance subtracted (the X-IF glue logic in `core_v_mini_mcu` and the CV32E40X X-IF logic remain); `A_CVE2V` = whole CVE2-V design (post-route). HIGH values are post-synthesis; for HIGH, compare with CVE2V only through the last row, where both are post-synthesis.

| Metric | LOW (post-route) | MEDIUM (post-route) | HIGH (post-synthesis) |
|---|---|---|---|
| A_V, LUT | 4,645 | 12,332 | 381,075 |
| A_V / A_SoC, LUT | 14.0% | 30.2% | 93.0% |
| A_V / (A_SoC − A_V), LUT | 16.3% | 43.3% | 1319.6% |
| A_SoC / A_CVE2V, LUT (post-route) | 1.13× | 1.39× | – (different stages; see post-synthesis row) |
| A_V, FF | 2,826 | 10,995 | 118,431 |
| A_V / A_SoC, FF | 8.0% | 25.3% | 78.5% |
| A_V / (A_SoC − A_V), FF | 8.7% | 33.8% | 364.7% |
| A_SoC / A_CVE2V, FF (post-route) | 1.09× | 1.35× | – (different stages; see post-synthesis row) |
| A_V, LUTRAM | 192 | 1,536 | 98,304 |
| A_V / A_SoC, LUTRAM | 100.0% | 100.0% | 100.0% |
| A_V, DSP | 5 | 17 | 257 |
| A_V / A_SoC, DSP | 62.5% | 85.0% | 98.8% |
| A_V, BRAM36 | 0 | 0 | 0 |
| A_V / A_SoC, BRAM36 | 0.0% | 0.0% | – |
| A_SoC / A_CVE2V, LUT, both post-synthesis | 1.14× | 1.44× | 13.81× |

CVE2-V reference (post-route): whole design 29,349 LUTs, 32,312 FFs, 0 LUTRAM, 128 BRAM36, 4 DSP. CPU subsystem (CVE2 with vector extension): 4,837 LUTs, 2,408 FFs, 4 DSP.

## 8. Timing, post-route

**Method for f_max.** The designs were implemented at a 66.66 ns (15.0 MHz) constraint. For every setup path inside the system clock domain (the worst path per endpoint, up to 5,000 endpoints), the smallest period the path would allow is T_min = T · (R − slack) / R, where R is the path's timing requirement: R = T for full-cycle paths and R = T/2 for half-cycle paths launched on the opposite clock edge. The estimate is f_max = 1 / max(T_min). Paths with a timing exception (the `set_max_delay` constraints on clock-domain-crossing FIFOs) are excluded. Clock skew and uncertainty are included as computed at the actual constraint. "Bound complete" = yes means that no path outside the examined set can have a larger T_min. A run constrained at a higher frequency would place and route differently, so f_max is an estimate, not a guaranteed frequency.

| Metric | LOW | MEDIUM | CVE2V |
|---|---|---|---|
| Constraint, system clock | 66.66 ns (15.0 MHz) | 66.66 ns (15.0 MHz) | 66.66 ns (15.0 MHz) |
| Worst setup slack, system clock, excluding exceptions (ns) | 43.994 | 41.817 | 35.501 |
| Critical-path T_min (ns) | 22.666 | 24.843 | 31.159 |
| Estimated f_max (MHz) | 44.1 | 40.3 | 32.1 |
| Bound complete | yes | yes | yes |
| Critical path: data-path delay (ns) | 22.309 | 24.511 | 30.508 |
| Critical path: logic delay / routing delay (ns) | 3.978 / 18.331 | 4.419 / 20.092 | 4.600 / 25.908 |
| Critical path: logic levels | 45 | 48 | 50 |
| Critical path: subsystems traversed, in order | peripheral_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → v_core → cpu_subsystem_i → v_core | peripheral_subsystem_i → ao_peripheral_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → v_core → cpu_subsystem_i → v_core | peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → system_bus_i → ao_peripheral_subsystem_i → system_bus_i → cpu_subsystem_i → system_bus_i → memory_subsystem_i |
| Worst hold slack, system clock (ns) | 0.010 | 0.010 | 0.010 |
| Design-wide WNS / TNS (ns), all clocks (see §8.3) | -5.266 / -735.152 (151 failing endpoints) | -4.938 / -723.340 (151 failing endpoints) | -5.176 / -671.335 (151 failing endpoints) |

Critical-path start and end registers:

- LOW: `peripheral_subsystem_i/obi_fifo_i/obi_resp_fifo_i/status_cnt_q_reg[0]/C` → `v_core/queue_pending_wr_q_reg[0]/R`
- MEDIUM: `peripheral_subsystem_i/spi_host_dma_i/u_data_fifos/u_rx_fifo/gen_normal_fifo.fifo_rptr_reg[3]/C` → `v_core/queue_data_q_reg[rs2][r][xval][14]/CE`
- CVE2V: `peripheral_subsystem_i/obi_fifo_i/obi_resp_fifo_i/status_cnt_q_reg[0]/C` → `memory_subsystem_i/ram11_i/tc_ram_i/U0/inst_blk_mem_gen/gnbram.gnativebmg.native_blk_mem_gen/valid.cstr/ramloop[1].ram.r/prim_noinit.ram/DEVICE_8SERIES.NO_BMM_INFO.SP.SIMPLE_PRIM36.ram/DINADIN[4]`

### 8.1 Worst path per region

Each cell gives T_min (implied f_max) and logic levels for the worst path of that class. Vicuna internal = both registers inside `v_core`; inbound = start outside, end inside; outbound = start inside, end outside. CPU rows use the same definitions with `cpu_subsystem_i`.

| Path class | LOW | MEDIUM | CVE2V |
|---|---|---|---|
| Vicuna internal | 19.33 ns (51.7 MHz), 43 levels | 21.85 ns (45.8 MHz), 42 levels | – |
| Vicuna inbound | 22.67 ns (44.1 MHz), 45 levels | 24.84 ns (40.3 MHz), 48 levels | – |
| Vicuna outbound | 18.09 ns (55.3 MHz), 31 levels | 19.83 ns (50.4 MHz), 36 levels | – |
| CPU internal | 18.21 ns (54.9 MHz), 46 levels | 20.76 ns (48.2 MHz), 45 levels | 25.69 ns (38.9 MHz), 51 levels |
| CPU inbound | 19.52 ns (51.2 MHz), 36 levels | 21.67 ns (46.2 MHz), 41 levels | 25.89 ns (38.6 MHz), 49 levels |
| CPU outbound | 21.36 ns (46.8 MHz), 55 levels | 23.86 ns (41.9 MHz), 52 levels | 31.04 ns (32.2 MHz), 52 levels |

- LOW, worst Vicuna-internal path: `v_core/genblk9[0].pipe/pipeline/unit_mux/genblk1[0].unit/lsu/lsu_queue/rd_pos_q_reg[0]/C` → `v_core/queue_pending_wr_q_reg[0]/R`
- MEDIUM, worst Vicuna-internal path: `v_core/genblk9[0].pipe/pipeline/unit_mux/genblk1[0].unit/lsu/lsu_queue/rd_pos_q_reg[0]/C` → `v_core/queue_data_q_reg[rs2][r][xval][14]/CE`

### 8.2 HIGH

No timing results: HIGH was not placed or routed because it does not fit the device (§6).

### 8.3 Failing inter-clock paths (not functional)

The negative design-wide WNS/TNS comes only from these clock-domain crossings:

- LOW: `clk_out1_xilinx_clk_wizard_clk_wiz_0_0` → `jtag_clk_pin`: WNS -5.266 ns, TNS -735.152 ns, 151 failing endpoints
- MEDIUM: `clk_out1_xilinx_clk_wizard_clk_wiz_0_0` → `jtag_clk_pin`: WNS -4.938 ns, TNS -723.34 ns, 151 failing endpoints
- CVE2V: `clk_out1_xilinx_clk_wizard_clk_wiz_0_0` → `jtag_clk_pin`: WNS -5.176 ns, TNS -671.335 ns, 151 failing endpoints

These paths are in the JTAG debug module's clock-domain crossing (`dmi_jtag_i/i_dmi_cdc`), clocked by the 10 MHz JTAG TCK. No `set_clock_groups` or `set_false_path` constraint excludes them, so Vivado analyses them as synchronous paths with a 0.02 ns requirement. They do not affect operation, do not involve Vicuna or the CPU, and are excluded from f_max.

## 9. Power (supplementary, low confidence)

| Metric | LOW | MEDIUM | CVE2V |
|---|---|---|---|
| Total On-Chip Power (W) | 0.737 | 0.740 | 0.737 |
| Dynamic (W) | 0.121 | 0.124 | 0.121 |
| Device Static (W) | 0.616 | 0.616 | 0.616 |
| Confidence Level | Low | Low | Low |

_Vectorless `report_power` at 15 MHz with default toggle rates; Vivado rates the confidence as Low. These values do not support energy or power claims; that would need switching activity from simulation (SAIF)._

## 10. Notes for interpreting and citing the results

1. **HIGH uses `VMEM_W=32`, not the requested 512.** `vproc_core` requires the load/store pipeline to be as wide as its memory interface (`XIF_MEM_W`), and `XIF_MEM_W` is fixed to 32 bits in `core_v_mini_mcu.sv.tpl` because the X-HEEP data bus is 32 bits wide; with `VMEM_W=512` elaboration stops with `$fatal`. VLEN (4096), the preset (`triple`) and `VPORT_POLICY` are as requested.
2. **HIGH has post-synthesis results only.** Do not report post-route area, f_max or power for HIGH. Compare HIGH with the other configurations only through the post-synthesis table (§6).
3. **f_max is a property of the whole SoC.** For each configuration it is set by the slowest path anywhere in the design (§1.2, §8). In LOW and MEDIUM that path ends in Vicuna's instruction-issue logic after passing through the bus and the CPU. In CVE2V it runs from the peripheral bus through the CPU into an SRAM bank. A higher f_max for a Vicuna configuration than for CVE2V therefore does not mean that Vicuna is a faster datapath; it means that the SoC's slowest path differs.
4. **Register-file storage differs between the two architectures.** Vicuna's vector registers are in dedicated LUTRAM, counted in its area. CVE2-V's vector registers are in the shared SoC SRAM (BRAM), which all configurations contain identically, so they add no area to CVE2V.
5. **The CPU differs between the two architectures.** LOW, MEDIUM and HIGH use the scalar CV32E40X plus Vicuna. CVE2V uses CVE2, whose vector extension is inside `cpu_subsystem_i`. Comparisons of whole designs (`A_SoC / A_CVE2V`) therefore include the CPU difference.
6. `TARGET_TECH` is not read by the Makefile or by the `vproc_config` generator, so it has no effect on these FPGA builds.
7. `make mcu-gen` re-runs `config-vicuna`. The build script passes the Vicuna parameters to both commands, and checks the generated package before and after the Vivado build and against the synthesis log (§4.2).
8. **Post-synthesis counts exclude out-of-context IP.** The SRAM banks (`xilinx_mem_gen_8192`) and the clock wizard are black boxes at synthesis, so post-synthesis BRAM counts are 0 and SoC LUT/FF counts omit the logic inside them; this applies to all four configurations equally (§6).
9. **HIGH Vicuna area includes logic re-parented by synthesis** (§7). Using only the `v_core` row would undercount Vicuna's DSPs (1 instead of 257) and part of its LUTs and FFs.
10. **Limits of the Vicuna vs. CVE2-V comparison.** (a) VLEN differs: CVE2-V uses 2048 bits, Vicuna 64, 512 or 4096; there is no Vicuna build at VLEN = 2048. (b) CVE2-V's vector registers (32 × 2048 bits = 8 KiB) occupy part of the 512 KiB SoC SRAM, which costs no extra area here but reduces the memory available to programs; Vicuna's register file is dedicated logic. (c) The host CPUs differ (CV32E40X vs CVE2), and there is no scalar-only build of either, so neither vector unit's cost is isolated against its own scalar core. (d) LOW → MEDIUM → HIGH changes VLEN, number of pipelines, pipeline widths and `VPORT_POLICY` together, so it is not a single-parameter sweep.
11. **Which overhead figure to use.** `A_V / A_SoC` (Vicuna's share of the SoC) is measured directly. `A_V / (A_SoC − A_V)` is the increase over the same SoC without Vicuna; it is derived by subtraction and keeps the X-IF issue buffer (§7). `A_SoC / A_CVE2V` compares two different architectures (see note 10). Name the metric explicitly when citing one.
12. f_max values come from one implementation run per design, with default strategies and a relaxed constraint, so they are indicative only. Their critical paths are over 80% routing delay. LOW's critical path ends on a register's synchronous reset pin (`/R`) inside `v_core`.
13. Area figures are counts of FPGA primitives, not normalized "equivalent LUTs". Report memory (LUTRAM, BRAM) and DSPs separately from logic LUTs.

**Not covered by this report** (do not infer these from it): performance (cycles, speed-up) and energy of any workload; f_max from runs constrained for speed or over several seeds; post-route results for HIGH; ASIC results; on-board execution of the bitstreams.

## 11. Files

Paths are relative to this report.

- `LOW/`: `meta.json` (build parameters and status), `metrics/` (all Vivado reports used here), `vivado_reports/` (Vivado's own run reports), `logs/` (build logs), plus the generated RTL packages and the routed checkpoint and bitstream.
- `MEDIUM/`: `meta.json` (build parameters and status), `metrics/` (all Vivado reports used here), `vivado_reports/` (Vivado's own run reports), `logs/` (build logs), plus the generated RTL packages and the routed checkpoint and bitstream.
- `HIGH/`: `meta.json` (build parameters and status), `metrics/` (all Vivado reports used here), `vivado_reports/` (Vivado's own run reports), `logs/` (build logs), plus the generated RTL packages.
- `CVE2V/`: `meta.json` (build parameters and status), `metrics/` (all Vivado reports used here), `vivado_reports/` (Vivado's own run reports), `logs/` (build logs), plus the generated RTL packages and the routed checkpoint and bitstream.
- `results.json`: machine-readable version of §1 and the key numbers of §4–§8.
