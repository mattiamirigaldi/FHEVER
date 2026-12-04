# ASIC synthesis results: X-HEEP + Vicuna (LOW / MEDIUM / HIGH)

## 2. Methodology

- **Tool:** Synopsys Design Compiler `R-2020.09`
- **Technology:** TSMC 65 nm LP. Target libraries (mapping): `tcbn65lpwc.db` `/tcbn65lplvtwc.db` (SVT + LVT standard cells, worst-case corner).
- **SRAM:** 16 banks × 32 KiB = 512 KiB, each a `TS1N65LPLL8192X32M16` macro (8192 × 32 bit), `ss1p08v125c` corner. Macros are black boxes, their area is the library area. They are not synthesized.
- **Top level:** `core_v_mini_mcu` (no pad ring). For the Vicuna configurations Vicuna (`v_core`) is instantiated inside `core_v_mini_mcu` and connected to the CV32E40X through the CORE-V-XIF, with one-entry issue and result buffers between the two (top-level logic, reported as *top-level glue*).
- **Compile:** `compile_ultra -no_autoungroup -no_boundary_optimization -timing -gate_clock` (DIAG_MODE=1): hierarchy preserved so that Vicuna and the CPU subsystem can be measured separately. No retiming, no boundary optimization across subsystems. Clock gating inserted with integrated clock-gating cells (`CKLNQD16LVT`, min. 3 bits per gate).
- **Constraints:** single system clock `SYSTEM_CLK` on `clk_i` with the period of each run. Clock uncertainty 0. Input and output delays 0 on all I/O (relative to `SYSTEM_CLK`); `rst_ni` falsepath; `i2s_sck_o` false path (the I2S serial clock is derived from `clk_i` and drives an output port). `JTAG_CLK` (`jtag_tck_i`) and `SPI_SLAVE_CLK` (`spi_slave_sck_i`), 100 ns each, asynchronous to `SYSTEM_CLK`. Ideal clocks (no clock tree), zero wire-load model (no net parasitics).
- **Vicuna overhead:** area of the `v_core` hierarchy divided by the area of the rest of the SoC (total − `v_core`) of the same run. The XIF buffers in the top level are not included in `v_core` (see *top-level glue*).


## 3. Configurations

| Parameter | LOW | MEDIUM | HIGH |
|---|---|---|---|
| `make config-vicuna` inputs | `VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some TARGET_TECH=asic VREG_TYPE=VREG_ASIC MUL_TYPE=MUL_GENERIC ASYNC_RESET=1` | `VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=asic VREG_TYPE=VREG_ASIC MUL_TYPE=MUL_GENERIC ASYNC_RESET=1` | `VPROC_CONFIG=triple VREG_W=2048 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=asic VREG_TYPE=VREG_ASIC MUL_TYPE=MUL_GENERIC ASYNC_RESET=1` |
| VLEN = VREG_W (bits) (`VREG_W`) | `128` | `512` | `2048` |
| VREG_TYPE (`VREG_TYPE`) | `VREG_ASIC` | `VREG_ASIC` | `VREG_ASIC` |
| VRF read ports (`VPORT_RD_CNT`) | `2` | `3` | `5` |
| VRF read-port widths (`VPORT_RD_W`) | `'{default: VREG_W}` | `'{default: VREG_W}` | `'{default: VREG_W}` |
| VRF write ports (`VPORT_WR_CNT`) | `1` | `1` | `2` |
| VRF write-port widths (`VPORT_WR_W`) | `'{default: VREG_W}` | `'{default: VREG_W}` | `'{default: VREG_W}` |
| Pipelines (`PIPE_CNT`) | `1` | `2` | `3` |
| Units per pipeline (`PIPE_UNITS`) | `'{
        (UNIT_CNT'(1) << UNIT_LSU) | (UNIT_CNT'(1) << UNIT_ALU) | (UNIT_CNT'(1) << UNIT_MUL) | (UNIT_CNT'(1) << UNIT_SLD) | (UNIT_CNT'(1) << UNIT_ELEM)
    }` | `'{
        (UNIT_CNT'(1) << UNIT_LSU) | (UNIT_CNT'(1) << UNIT_ALU) | (UNIT_CNT'(1) << UNIT_ELEM), (UNIT_CNT'(1) << UNIT_MUL) | (UNIT_CNT'(1) << UNIT_SLD)
    }` | `'{
        (UNIT_CNT'(1) << UNIT_LSU), (UNIT_CNT'(1) << UNIT_ALU) | (UNIT_CNT'(1) << UNIT_ELEM), (UNIT_CNT'(1) << UNIT_MUL) | (UNIT_CNT'(1) << UNIT_SLD)
    }` |
| Pipeline datapath widths (`PIPE_W`) | `'{32}` | `'{32, 128}` | `'{32, 1024, 1024}` |
| VLSU queue size (`VLSU_QUEUE_SZ`) | `4` | `4` | `4` |
| MUL_TYPE (`MUL_TYPE`) | `MUL_GENERIC` | `MUL_GENERIC` | `MUL_GENERIC` |
| ASYNC_RESET (`ASYNC_RESET`) | `1'b1` | `1'b1` | `1'b1` |
| Instruction queue size (`INSTR_QUEUE_SZ`) | `2` | `2` | `2` |
| Host CPU | CV32E40X, X_EXT=1 | CV32E40X, X_EXT=1 | CV32E40X, X_EXT=1 |

ASIC implementation options of Vicuna (set through `make config-vicuna`, see `config.mk`): `VREG_TYPE=VREG_ASIC` (vector register file = one flip-flop array of 32 × VLEN bits shared by all read ports; the FPGA flow uses `VREG_GENERIC`, which keeps one copy per read/write-port pair), `MUL_TYPE=MUL_GENERIC` (no FPGA DSP primitives), `ASYNC_RESET=1` (asynchronous active-low reset, as the rest of X-HEEP). `TARGET_TECH` is not read by the Makefile nor by the `vproc_config` generator.


## 4. Area (reference clock period 14 ns)

| Config | Period (ns) | Total area (mm²) | SRAM macros (mm²) | Std-cell logic (mm²) | Vicuna `v_core` (mm²) | CPU subsystem (mm²) | Vicuna % of total | Vicuna % of logic | Vicuna overhead vs. SoC w/o Vicuna | Vicuna overhead vs. logic w/o Vicuna | Logic (kGE) | Vicuna (kGE) | CPU subsystem (kGE) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| LOW | 14 | 3.3236 | 2.7707 | 0.5529 | 0.1195 | 0.0463 | 3.6% | 21.6% | +3.7% | +27.6% | 384.0 | 83.0 | 32.1 |
| MEDIUM | 14 | 3.6233 | 2.7707 | 0.8526 | 0.4190 | 0.0464 | 11.6% | 49.1% | +13.1% | +96.6% | 592.1 | 291.0 | 32.2 |
| HIGH | 13 | 5.8744 | 2.7707 | 3.1037 | 2.6699 | 0.0465 | 45.4% | 86.0% | +83.3% | +615.4% | 2,155.3 | 1,854.1 | 32.3 |

Area breakdown by subsystem (µm², reference period):

| Config | `v_core` | `cpu_subsystem_i` | `memory_subsystem_i` | `peripheral_subsystem_i` | `ao_peripheral_subsystem_i` | `debug_subsystem_i` | `system_bus_i` | top-level glue | Total |
|---|---|---|---|---|---|---|---|---|---|
| LOW | 119,498 | 46,293 | 2,771,261 | 171,550 | 176,447 | 33,048 | 4,281 | 1,229 | 3,323,637 |
| MEDIUM | 418,986 | 46,358 | 2,771,261 | 171,582 | 176,511 | 33,053 | 4,303 | 1,230 | 3,623,314 |
| HIGH | 2,669,866 | 46,539 | 2,771,259 | 171,567 | 176,565 | 33,069 | 4,282 | 1,229 | 5,874,405 |

Cell statistics (reference period, from `report_qor`):

| Config | Leaf cells | Combinational | Sequential | Buf/Inv | Macros | Comb. area (µm²) | Non-comb. area (µm²) | Flip-flops | Latches | Gated registers |
|---|---|---|---|---|---|---|---|---|---|---|
| LOW | 137,382 | 92,528 | 44,854 | 10,898 | 0 | 211,559 | 341,362 | 42822 | 0 | 38,024 / 42,806 |
| MEDIUM | 201,183 | 133,678 | 67,505 | 14,796 | 0 | 343,415 | 509,183 | 63919 | 0 | 57,989 / 63,903 |
| HIGH | 812,692 | 629,338 | 183,354 | 66,855 | 0 | 1,751,055 | 1,352,635 | 173606 | 0 | 158,558 / 173,590 |

`Macros` counts library cells marked as macros; the SRAMs appear in *SRAM macros* (black-box area) regardless.


HIGH is reported at 13 ns: its 14 ns compile failed (4 of 5 periods completed).

Critical path (worst setup path of `SYSTEM_CLK`) per run:

| Config | T (ns) | Startpoint | Endpoint | Subsystems crossed |
|---|---|---|---|---|
| LOW | 15 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][5]/CP` | `v_core/genblk6.instr_queue/last_wr_q_reg/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> cpu_subsystem_i -> U24 -> v_core |
| LOW | 14.5 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][16]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[3].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| LOW | 14 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][5]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[0].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| LOW | 13.5 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][5]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[2].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| LOW | 13 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][19]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[3].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| MEDIUM | 15 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][5]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[3].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| MEDIUM | 14.5 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][15]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[2].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| MEDIUM | 14 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][19]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[2].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| MEDIUM | 13.5 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][19]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[2].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| MEDIUM | 13 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][17]/CP` | `v_core/genblk9[0].pipe/genblk2.pipeline/state_q_reg[xval][26]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> cpu_subsystem_i -> U24 -> U25 -> v_core |
| HIGH | 15 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][5]/CP` | `v_core/dispatcher/pend_vreg_wr_map_q_reg[11]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> cpu_subsystem_i -> U24 -> v_core |
| HIGH | 14.5 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][5]/CP` | `v_core/genblk6.instr_queue/last_wr_q_reg/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> cpu_subsystem_i -> U24 -> v_core |
| HIGH | 13.5 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][17]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[0].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |
| HIGH | 13 | `cpu_subsystem_i/gen_cv32e40x.cv32e40x_core_i/if_stage_i/if_id_pipe_o_reg[instr][bus_resp][rdata][15]/CP` | `ao_peripheral_subsystem_i/dma_subsystem_i/dma_i_gen[0].dma_i/dma_read_unit_i/trsp_src_ptr_reg_reg[31]/D` | cpu_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i -> system_bus_i -> ao_peripheral_subsystem_i |


## 5. Vicuna internal area breakdown (reference period: LOW / MEDIUM 14 ns, HIGH 13 ns, µm²)

| Vicuna sub-block | LOW | MEDIUM | HIGH |
|---|---|---|---|
| `dec` | 1,409 (1.2%) | 1,457 (0.3%) | 1,448 (0.1%) |
| `genblk6.instr_queue` | 2,863 (2.4%) | 2,912 (0.7%) | 2,957 (0.1%) |
| `genblk9[0].pipe` | 64,893 (54.3%) | 68,384 (16.3%) | 113,130 (4.2%) |
| `genblk9[1].pipe` | – | 115,801 (27.6%) | 446,005 (16.7%) |
| `genblk9[2].pipe` | – | – | 706,072 (26.4%) |
| `queue_pending_wr` | 928 (0.8%) | 928 (0.2%) | 928 (0.0%) |
| `result_if` | 876 (0.7%) | 899 (0.2%) | 923 (0.0%) |
| `vregfile` | 43,549 (36.4%) | 221,142 (52.8%) | 1,379,941 (51.7%) |
| other (sub-blocks < 0.5%, clock gates, local logic) | 4,979 (4.2%) | 10,747 (2.6%) | 24,718 (0.9%) |
| **`v_core` total** | 119,498 | 418,986 | 2,669,866 |


`genblkN[i].pipe` are the vector pipelines (execution units, operand/result buffers).

`vregfile` is the vector register file (32 × VLEN bits).


## Notes

- Synthesis-only results: ideal clocks, no clock-tree, zero wire-load model (no net parasitics), no placement. Post-layout timing will be worse and area larger (clock tree, buffering, hold fixing).
-no_boundary_optimization`, no retiming
- The SRAM area (16 macros, 512 KiB) dominates the total and is identical in all configurations.
- ASIC and FPGA results use different Vicuna register-file implementations (`VREG_ASIC` vs. `VREG_GENERIC`) and reset styles (asynchronous vs. synchronous). The vector register file is still flip-flop based (no SRAM macro: Vicuna needs several same-cycle read ports and combinational read).
- HIGH uses `VMEM_W=32` instead of 512 (X-HEEP data bus and `XIF_MEM_W` are 32 bits).
- Vicuna RTL was modified to be synthesized by DC : (1)  `function static` → `function automatic` and the computed address-width parameter arrays `VADDR_*` changed from unpacked to packed (no functional change). (2) the upstream `VREG_ASIC` register file wrote its array from one `always_ff` per read/write-port pair (multiple drivers, not synthesizable) and was rewritten with a single write process. (3) `VREG_TYPE`, `MUL_TYPE` and `ASYNC_RESET` made configurable in `config.mk`.

