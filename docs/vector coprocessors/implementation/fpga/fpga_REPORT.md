# FPGA Results: X-HEEP + Vicuna (LOW / MEDIUM / HIGH)

**How to read this report**

- **Configurations.** `LOW`, `MEDIUM` and `HIGH` are X-HEEP with the CV32E40X core and the Vicuna vector coprocessor (instance `v_core`).
- **Result stage.** All three configurations were fully implemented. Their numbers are **post-route**: area after placement, timing after routing.
- **Tool**: AMD Vivado 2022.2.
- **Units.** Resource counts are absolute numbers of FPGA primitives: LUT = 6-input look-up table, FF = flip-flop, LUTRAM = LUT used as distributed RAM, DSP = DSP48E2 slice, BRAM36 = 36 Kb block RAM. Times are in ns and frequencies in MHz. 

## 1. Key results

### 1.1 Area

Device: `xczu7ev-ffvc1156-2-e` (AMD Zynq UltraScale+ ZU7EV on the ZCU104 board), with 230,400 LUTs available.

| Config | Stage | Fits device | SoC LUTs | SoC FFs | SoC LUTRAM | SoC DSP | SoC BRAM36 | Vicuna LUTs | Vicuna FFs | Vicuna LUTRAM | Vicuna DSP | Vicuna % of SoC LUTs | CPU subsystem LUTs | CPU subsystem FFs |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| LOW | post-route | yes | 33,395 | 35,924 | 256 | 8 | 128 | 4,936 | 3,437 | 256 | 5 | 14.8% | 3,969 | 2,454 |
| MEDIUM | post-route | yes | 40,798 | 43,482 | 1,536 | 20 | 128 | 12,332 | 10,995 | 1,536 | 17 | 30.2% | 3,957 | 2,454 |
| HIGH | post-route | yes | 160,349 | 93,476 | 24,576 | 132 | 128 | 131,886 | 60,988 | 24,576 | 129 | 82.2% | 3,961 | 2,454 |

_CPU subsystem: CV32E40X (scalar) for LOW, MEDIUM and HIGH._

_All implemented designs meet setup and hold timing in the system clock domain at 15 MHz._


## 4. Configurations

### 4.1 Build commands

**LOW**: Vicuna LOW: compact preset (1 pipeline, 32-bit), VLEN=128, CV32E40X host with X-IF

```sh
make clean-all
make config-vicuna VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some TARGET_TECH=fpga
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some TARGET_TECH=fpga
make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1
```

**MEDIUM**: Vicuna MEDIUM: dual preset (2 pipelines), VLEN=512, VPORT_POLICY=few, CV32E40X host with X-IF

```sh
make clean-all
make config-vicuna VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=fpga
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=fpga
make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1
```

**HIGH**: Vicuna HIGH: triple preset (3 pipelines), VLEN=2048, VPORT_POLICY=some (1024-bit ALU and MUL pipelines), VMEM_W=32, CV32E40X host with X-IF

```sh
make clean-all
make config-vicuna VPROC_CONFIG=triple VREG_W=2048 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=fpga
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 VPROC_CONFIG=triple VREG_W=2048 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=fpga
make vivado-fpga FPGA_BOARD=zcu104 FUSESOC_PARAM=--X_EXT=1
```

### 4.2 Vicuna parameters

The first four rows are the inputs to `make config-vicuna`. The remaining rows are copied from the generated `vproc_config.sv` package that was synthesized, plus the parameters set on the `vproc_core` instance in `core_v_mini_mcu.sv.tpl`. Vicuna units: VLSU = load/store, VALU = integer ALU, VMUL = multiplier, VSLD = slide, VELEM = element/permutation.

| Parameter | LOW | MEDIUM | HIGH |
|---|---|---|---|
| `VPROC_CONFIG` (preset) | `compact` | `dual` | `triple` |
| `VREG_W` (input) | 128 | 512 | 2048 |
| `VMEM_W` (input) | 32 (default) | 32 (default) | 32 |
| `VPORT_POLICY` (input) | `some` | `few` | `some` |
| Vector register length VLEN = `VREG_W` (bits) | 128 | 512 | 2048 |
| Vector register file size (32 × VLEN, bits) | 4,096 | 16,384 | 65,536 |
| `VREG_TYPE` | VREG_GENERIC | VREG_GENERIC | VREG_GENERIC |
| Register-file read ports (`VPORT_RD_CNT`) | 2 | 3 | 5 |
| Register-file write ports (`VPORT_WR_CNT`) | 1 | 1 | 2 |
| Number of pipelines (`PIPE_CNT`) | 1 | 2 | 3 |
| Pipeline datapath widths, bits (`PIPE_W`) | `'{32}` | `'{32, 128}` | `'{32, 1024, 1024}` |
| Units per pipeline | pipe0: VLSU, VALU, VMUL, VSLD, VELEM | pipe0: VLSU, VALU, VELEM<br>pipe1: VMUL, VSLD | pipe0: VLSU<br>pipe1: VALU, VELEM<br>pipe2: VMUL, VSLD |
| Read ports / write port per pipeline | pipe0: 1 read, write port 0 | pipe0: 1 read, write port 0<br>pipe1: 1 read, write port 0 | pipe0: 1 read, write port 0<br>pipe1: 1 read, write port 0<br>pipe2: 2 read, write port 1 |
| `PIPE_VPORT_CNT` | `'{1}` | `'{1, 1}` | `'{1, 1, 2}` |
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
| LOW | 32 | VREG_W=128, UNITS=11111, MAX_OP_W=32, VPORT_CNT=1 |
| MEDIUM | 32 | VREG_W=512, UNITS=10011, MAX_OP_W=32, VPORT_CNT=1<br>VREG_W=512, UNITS=01100, MAX_OP_W=128, VPORT_CNT=1 |
| HIGH | 32 | VREG_W=2048, UNITS=00001, MAX_OP_W=32, VPORT_CNT=1<br>VREG_W=2048, UNITS=10010, MAX_OP_W=1024, VPORT_CNT=1<br>VREG_W=2048, UNITS=01100, MAX_OP_W=1024, VPORT_CNT=2 |


## 5. Area, post-route (whole design)

Post-placement `report_utilization` of the whole design. Percentages are of device capacity.

| Resource | Available | LOW | MEDIUM | HIGH |
|---|---|---|---|---|
| LUTs (total) | 230,400 | 33,395 (14.49%) | 40,798 (17.71%) | 160,349 (69.60%) |
| LUTs used as logic | 230,400 | 33,071 (14.35%) | 39,131 (16.98%) | 135,103 (58.64%) |
| LUTs used as distributed RAM (LUTRAM) | – | 256 | 1,536 | 24,576 |
| LUTs used as shift registers | – | 68 | 131 | 670 |
| Flip-flops | 460,800 | 35,924 (7.80%) | 43,482 (9.44%) | 93,476 (20.29%) |
| CARRY8 | 28,800 | 752 (2.61%) | 771 (2.68%) | 1,343 (4.66%) |
| F7 muxes | 115,200 | 2,412 (2.09%) | 2,422 (2.10%) | 10,885 (9.45%) |
| F8 muxes | 57,600 | 1,004 (1.74%) | 1,003 (1.74%) | 2,657 (4.61%) |
| Occupied CLBs | 28,800 | 7,986 (27.73%) | 9,793 (34.00%) | 27,239 (94.58%) |
| BRAM36 | 312 | 128 (41.03%) | 128 (41.03%) | 128 (41.03%) |
| URAM | 96 | 0 (0.00%) | 0 (0.00%) | 0 (0.00%) |
| DSP48E2 | 1,728 | 8 (0.46%) | 20 (1.16%) | 132 (7.64%) |

_Post-placement LUT totals include LUT combining (two small functions packed into one 6-input LUT), so in the hierarchical tables a parent's LUT count can be slightly lower than the sum of its children._

## 6. Area breakdown by block

Hierarchical `report_utilization`. Columns are absolute counts. `% SoC LUT` / `% SoC FF` are the block's share of the whole design. The rows below `SoC total` list every block of the design, so they add up to the total, except that LUT combining can make the total a few LUTs lower than the sum.

### 6.1 LOW (post-route)

| Block | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % SoC LUT | % SoC FF |
|---|---|---|---|---|---|---|---|---|---|
| SoC total | 33,395 | 33,071 | 256 | 68 | 35,924 | 128 | 8 | 100.0% | 100.0% |
| cpu_subsystem_i | 3,969 | 3,969 | 0 | 0 | 2,454 | 0 | 3 | 11.9% | 6.8% |
| v_core (Vicuna) | 4,936 | 4,612 | 256 | 68 | 3,437 | 0 | 5 | 14.8% | 9.6% |
| memory_subsystem_i | 432 | 432 | 0 | 0 | 17 | 128 | 0 | 1.3% | 0.0% |
| ao_peripheral_subsystem_i | 11,976 | 11,976 | 0 | 0 | 12,372 | 0 | 0 | 35.9% | 34.4% |
| peripheral_subsystem_i | 8,870 | 8,870 | 0 | 0 | 14,617 | 0 | 0 | 26.6% | 40.7% |
| debug_subsystem_i | 1,918 | 1,918 | 0 | 0 | 2,802 | 0 | 0 | 5.7% | 7.8% |
| system_bus_i | 1,233 | 1,233 | 0 | 0 | 42 | 0 | 0 | 3.7% | 0.1% |
| core_v_mini_mcu_i own logic (Vicuna builds: X-IF issue buffer) | 0 | 0 | 0 | 0 | 134 | 0 | 0 | 0.0% | 0.4% |
| pad_control_i | 25 | 25 | 0 | 0 | 18 | 0 | 0 | 0.1% | 0.1% |
| pad_ring_i | 50 | 50 | 0 | 0 | 0 | 0 | 0 | 0.1% | 0.0% |
| rstgen_i | 6 | 6 | 0 | 0 | 4 | 0 | 0 | 0.0% | 0.0% |
| FPGA wrapper own logic | 2 | 2 | 0 | 0 | 27 | 0 | 0 | 0.0% | 0.1% |

Vicuna internal breakdown for LOW. Paths are relative to `v_core`: `pipeN` is vector pipeline N; `unpack` reads operands from the register file; `unit_mux` contains the functional units (`lsu`, `alu`, `mul`, `sld`, `elem`); `pack` writes results back; `[own logic]` is logic not inside any child block. Shown: blocks down to the functional units, except blocks with less than 0.5% of Vicuna's LUTs and FFs.

| Block (path in v_core) | Module | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % of v_core LUTs |
|---|---|---|---|---|---|---|---|---|---|
| v_core (total) | vproc_core | 4,936 | 4,612 | 256 | 68 | 3,437 | 0 | 5 | 100.0% |
| v_core [own logic] | vproc_core | 337 | 337 | 0 | 0 | 350 | 0 | 0 | 6.8% |
| dispatcher | vproc_dispatcher | 50 | 50 | 0 | 0 | 32 | 0 | 0 | 1.0% |
| pipe0 | vproc_pipeline_wrapper | 3,698 | 3,630 | 0 | 68 | 2,781 | 0 | 5 | 74.9% |
| pipe0 [own logic] | vproc_pipeline | 235 | 235 | 0 | 0 | 242 | 0 | 0 | 4.8% |
| pipe0/pack | vproc_vregpack | 208 | 208 | 0 | 0 | 188 | 0 | 0 | 4.2% |
| pipe0/unit_mux | vproc_unit_mux | 1,714 | 1,714 | 0 | 0 | 1,138 | 0 | 5 | 34.7% |
| pipe0/unit_mux/lsu | vproc_lsu | 113 | 113 | 0 | 0 | 263 | 0 | 1 | 2.3% |
| pipe0/unit_mux/alu | vproc_alu | 792 | 792 | 0 | 0 | 354 | 0 | 0 | 16.0% |
| pipe0/unit_mux/mul | vproc_mul | 327 | 327 | 0 | 0 | 245 | 0 | 4 | 6.6% |
| pipe0/unit_mux/sld | vproc_sld | 46 | 46 | 0 | 0 | 149 | 0 | 0 | 0.9% |
| pipe0/unit_mux [own logic] | vproc_unit_wrapper | 0 | 0 | 0 | 0 | 22 | 0 | 0 | 0.0% |
| pipe0/unit_mux/elem | vproc_elem | 88 | 88 | 0 | 0 | 88 | 0 | 0 | 1.8% |
| pipe0/unit_mux/unit_queue | vproc_queue | 348 | 348 | 0 | 0 | 17 | 0 | 0 | 7.1% |
| pipe0/unpack | vproc_vregunpack | 1,546 | 1,478 | 0 | 68 | 1,213 | 0 | 0 | 31.3% |
| instr_queue | vproc_queue | 173 | 173 | 0 | 0 | 239 | 0 | 0 | 3.5% |
| result_if | vproc_result | 428 | 428 | 0 | 0 | 35 | 0 | 0 | 8.7% |
| vregfile | vproc_vregfile | 256 | 0 | 256 | 0 | 0 | 0 | 0 | 5.2% |

### 6.2 MEDIUM (post-route)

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

### 6.3 HIGH (post-route)

| Block | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % SoC LUT | % SoC FF |
|---|---|---|---|---|---|---|---|---|---|
| SoC total | 160,349 | 135,103 | 24,576 | 670 | 93,476 | 128 | 132 | 100.0% | 100.0% |
| cpu_subsystem_i | 3,961 | 3,961 | 0 | 0 | 2,454 | 0 | 3 | 2.5% | 2.6% |
| v_core (Vicuna) | 131,886 | 106,640 | 24,576 | 670 | 60,988 | 0 | 129 | 82.2% | 65.2% |
| memory_subsystem_i | 435 | 435 | 0 | 0 | 17 | 128 | 0 | 0.3% | 0.0% |
| ao_peripheral_subsystem_i | 11,974 | 11,974 | 0 | 0 | 12,372 | 0 | 0 | 7.5% | 13.2% |
| peripheral_subsystem_i | 8,866 | 8,866 | 0 | 0 | 14,618 | 0 | 0 | 5.5% | 15.6% |
| debug_subsystem_i | 1,924 | 1,924 | 0 | 0 | 2,802 | 0 | 0 | 1.2% | 3.0% |
| system_bus_i | 1,234 | 1,234 | 0 | 0 | 42 | 0 | 0 | 0.8% | 0.0% |
| core_v_mini_mcu_i own logic (Vicuna builds: X-IF issue buffer) | 0 | 0 | 0 | 0 | 134 | 0 | 0 | 0.0% | 0.1% |
| pad_control_i | 25 | 25 | 0 | 0 | 18 | 0 | 0 | 0.0% | 0.0% |
| pad_ring_i | 50 | 50 | 0 | 0 | 0 | 0 | 0 | 0.0% | 0.0% |
| rstgen_i | 12 | 12 | 0 | 0 | 4 | 0 | 0 | 0.0% | 0.0% |
| FPGA wrapper own logic | 2 | 2 | 0 | 0 | 27 | 0 | 0 | 0.0% | 0.0% |

Vicuna internal breakdown for HIGH. Paths are relative to `v_core`: `pipeN` is vector pipeline N; `unpack` reads operands from the register file; `unit_mux` contains the functional units (`lsu`, `alu`, `mul`, `sld`, `elem`); `pack` writes results back; `[own logic]` is logic not inside any child block. Shown: blocks down to the functional units, except blocks with less than 0.5% of Vicuna's LUTs and FFs.

| Block (path in v_core) | Module | Total LUTs | Logic LUTs | LUTRAMs | SRLs | FFs | RAMB36 | DSP Blocks | % of v_core LUTs |
|---|---|---|---|---|---|---|---|---|---|
| v_core (total) | vproc_core | 131,886 | 106,640 | 24,576 | 670 | 60,988 | 0 | 129 | 100.0% |
| v_core [own logic] | vproc_core | 428 | 428 | 0 | 0 | 562 | 0 | 0 | 0.3% |
| pipe0 | vproc_pipeline_wrapper | 5,765 | 5,718 | 0 | 47 | 11,174 | 0 | 1 | 4.4% |
| pipe0/pack | vproc_vregpack | 2,359 | 2,359 | 0 | 0 | 2,316 | 0 | 0 | 1.8% |
| pipe0/unit_mux/lsu | vproc_lsu | 300 | 300 | 0 | 0 | 263 | 0 | 1 | 0.2% |
| pipe0/unpack | vproc_vregunpack | 2,562 | 2,515 | 0 | 47 | 8,395 | 0 | 0 | 1.9% |
| pipe1 | vproc_pipeline_wrapper | 50,150 | 49,581 | 0 | 569 | 25,606 | 0 | 0 | 38.0% |
| pipe1/pack | vproc_vregpack | 2,395 | 2,395 | 0 | 0 | 2,592 | 0 | 0 | 1.8% |
| pipe1/unit_mux | vproc_unit_mux | 34,997 | 34,997 | 0 | 0 | 8,640 | 0 | 0 | 26.5% |
| pipe1/unit_mux [own logic] | vproc_unit_wrapper | 2,429 | 2,429 | 0 | 0 | 26 | 0 | 0 | 1.8% |
| pipe1/unit_mux/alu | vproc_alu | 31,027 | 31,027 | 0 | 0 | 8,509 | 0 | 0 | 23.5% |
| pipe1/unit_mux/elem | vproc_elem | 167 | 167 | 0 | 0 | 88 | 0 | 0 | 0.1% |
| pipe1/unit_mux/unit_queue | vproc_queue__parameterized2_191 | 1,499 | 1,499 | 0 | 0 | 17 | 0 | 0 | 1.1% |
| pipe1/unpack | vproc_vregunpack | 12,541 | 11,972 | 0 | 569 | 14,178 | 0 | 0 | 9.5% |
| pipe2 | vproc_pipeline_wrapper | 36,420 | 36,366 | 0 | 54 | 23,328 | 0 | 128 | 27.6% |
| pipe2/pack | vproc_vregpack | 2,299 | 2,299 | 0 | 0 | 2,316 | 0 | 0 | 1.7% |
| pipe2/unit_mux | vproc_unit_mux | 28,080 | 28,080 | 0 | 0 | 9,411 | 0 | 128 | 21.3% |
| pipe2/unit_mux [own logic] | vproc_unit_wrapper | 10,584 | 10,584 | 0 | 0 | 0 | 0 | 0 | 8.0% |
| pipe2/unit_mux/mul | vproc_mul | 10,134 | 10,134 | 0 | 0 | 5,801 | 0 | 128 | 7.7% |
| pipe2/unit_mux/sld | vproc_sld | 6,223 | 6,223 | 0 | 0 | 3,593 | 0 | 0 | 4.7% |
| pipe2/unit_mux/unit_queue | vproc_queue | 1,177 | 1,177 | 0 | 0 | 17 | 0 | 0 | 0.9% |
| pipe2/unpack | vproc_vregunpack | 5,726 | 5,672 | 0 | 54 | 11,446 | 0 | 0 | 4.3% |
| vregfile | vproc_vregfile | 38,525 | 13,949 | 24,576 | 0 | 0 | 0 | 0 | 29.2% |


### 6.4 Vicuna overhead summary

Definitions: `A_V` = Vicuna instance (`v_core`); `A_SoC` = whole design; `A_SoC − A_V` = the same SoC with Vicuna's instance subtracted (the X-IF glue logic in `core_v_mini_mcu` and the CV32E40X X-IF logic remain).

| Metric | LOW (post-route) | MEDIUM (post-route) | HIGH (post-route) |
|---|---|---|---|
| A_V, LUT | 4,936 | 12,332 | 131,886 |
| A_V / A_SoC, LUT | 14.8% | 30.2% | 82.2% |
| A_V / (A_SoC − A_V), LUT | 17.3% | 43.3% | 463.4% |
| A_V, FF | 3,437 | 10,995 | 60,988 |
| A_V / A_SoC, FF | 9.6% | 25.3% | 65.2% |
| A_V / (A_SoC − A_V), FF | 10.6% | 33.8% | 187.7% |
| A_V, LUTRAM | 256 | 1,536 | 24,576 |
| A_V / A_SoC, LUTRAM | 100.0% | 100.0% | 100.0% |
| A_V, DSP | 5 | 17 | 129 |
| A_V / A_SoC, DSP | 62.5% | 85.0% | 97.7% |
| A_V, BRAM36 | 0 | 0 | 0 |
| A_V / A_SoC, BRAM36 | 0.0% | 0.0% | 0.0% |
