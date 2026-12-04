# Vicuna Vector Coprocessor — CV-X-IF Integration

## Overview

Vicuna is a **RISC-V vector coprocessor** that adds RISC-V Vector (RVV) execution to a scalar X-HEEP core. It is attached to the core through the **Core-V eXtension Interface (CV-X-IF)** rather than being part of the core pipeline.
The coprocessor has its own vector register file and vector execution pipelines (vector load/store, ALU, MUL, slide, element).


In this integration:

- The scalar core (CV32E40X) continues to fetch, decode, and retire instructions.
- Vector instructions that the core does not recognize are **offloaded to Vicuna** over the CV-X-IF issue/result channels.
- Vicuna's vector loads and stores go through the core's load/store unit (CV-X-IF memory channels). Vicuna has no bus port of its own.

### Role in X-HEEP

| Aspect | Description |
| --- | --- |
| Type | Vector coprocessor (RVV) |
| Attach point | CV-X-IF (issue / commit / result / memory channels) |
| Instance | `v_core` (`vproc_core`) inside `core_v_mini_mcu` (`hw/core-v-mini-mcu/core_v_mini_mcu.sv.tpl`) |
| Host core | CV32E40X (see [Core compatibility](#core-compatibility)) |
| Purpose | Provide vector acceleration for the SEAL-embedded workload |

## CV-X-IF Interface Connection

The interface used is **CV-X-IF version 0.7**.

Vicuna is instantiated **inside `core_v_mini_mcu`** (`hw/core-v-mini-mcu/core_v_mini_mcu.sv.tpl`), next to `cpu_subsystem_i`, and not in the system wrapper (`hw/system/x_heep_system.sv.tpl`). It was moved there so that the MCU, which is what the FPGA and ASIC flows synthesize, contains the coprocessor. 

Inside `core_v_mini_mcu` the connection uses two interface instances, one per side:

| Instance | Interface type | Side | Parameters |
| --- | --- | --- | --- |
| `host_xif` | `if_xif` (CV32E40X package) | CPU (`cpu_subsystem_i`) | `X_NUM_RS = 3`, `X_ID_WIDTH = 4`, `X_MEM_WIDTH = 32`, `X_RFR_WIDTH = 32`, `X_RFW_WIDTH = 32`, `X_MISA = 0`, `X_ECS_XS = 0` |
| `vcore_xif` | `vproc_xif` (Vicuna package) | coprocessor (`v_core`) | `X_NUM_RS = 3`, `X_ID_WIDTH = 4`, `X_MEM_WIDTH = 32`, `X_RFR_WIDTH = 32`, `X_RFW_WIDTH = 32`, `X_MISA = 0` |

`v_core` is instantiated with `XIF_ID_W = 4`, `XIF_MEM_W = 32` and `DONT_CARE_ZERO = 1`. The CPU's XIF is enabled with `X_EXT = 1`. 
A transfer happens when `valid` and `ready` are both high in the same cycle. The response fields (`issue_resp`, `mem_resp`) are valid in that cycle.
The glue logic between the two instances is described below. The channels are:

| CV-X-IF channel | Direction | Purpose |
| --- | --- | --- |
| `issue` | CPU → Vicuna | Offload one instruction : Instruction request, operands, and accept/writeback response. |
| `commit` | CPU → Vicuna | Commit / kill notification. The instruction is no longer speculative, or is killed. |
| `result` | Vicuna → CPU | Scalar writeback and completion of an instruction. Writeback result, exception, error/dbg flags |
| `memory` | CPU → Vicuna | Memory request/response for vector loads and stores through the CPU's LSU.|
| `compressed` | core → coprocessor | Offload of compressed instructions. **Not used** |

| Channel | Glue in `core_v_mini_mcu` |
| --- | --- |
| issue | one-entry buffer (see [Hardware modifications](#hardware-modifications--breaking-the-combinational-loop)) |
| result | one-entry buffer |
| commit | direct connection |
| memory request / response / result | direct connection |
| compressed | not connected |


Other `vproc_core` ports are left unconnected: `pending_load_o`, `pending_store_o`, the vector CSR ports (`csr_vtype_o`, `csr_vl_o`, `csr_vlenb_o`, `csr_vstart_*`, `csr_vxrm_*`, `csr_vxsat_*`) and `pend_vreg_wr_map_o`. Vicuna keeps its CSRs internally. Vector CSR reads are executed as offloaded instructions.

## Core Compatibility

> **The Vicuna integration works only with `cv32e40x`, not with `cv32e40px`.**

| Core | Status | Offloading model |
| --- | --- | --- |
| CV32E40X | ✅ Supported | speculative, in order, follows the CV-X-IF protocol |
| CV32E40PX | ❌ Not supported | simplified, non-speculative. Several signals hard-wired |

Both cores connect to the same `if_xif` ports in `cpu_subsystem.sv.tpl` and use the same interface structure (Vicuna's own `vproc_xif` is the older variant, without `ecs` fields and compressed channel). The incompatibility is **behavioural**, not a difference in interface version.

### Handshake difference (summary)

| Behaviour | CV32E40X | CV32E40PX |
| --- | --- | --- |
| Instructions offloaded | illegal for the decoder, **and all CSR instructions** | illegal for the decoder (not branches/jumps) |
| `issue_valid` | `instr_valid && ex_ready && (illegal \|\| csr) && !(accepted_q \|\| rejected_q)` | `illegal && !branch_or_jump && !offloaded_q && instr_valid && !illegal_forwarding_prevention` |
| Instruction rejected (illegal-instruction trap) | `issue_valid && issue_ready && !accept` | `illegal && instr_valid && issue_ready && !accept`: **does not require `issue_valid`** |
| Commit | once per instruction, when older instructions can no longer fault; `commit_kill` used | `commit_valid = issue_valid`; `commit_kill` tied to 0 |
| Result acceptance | `result_ready` only while the offloaded instruction is in WB (blocking) | `result_ready` tied to 1; a scoreboard on `rd` (non-blocking) |
| Memory | `mem_ready` from the LSU; bus errors and instruction ID returned | `mem_ready = ex_ready`; `exc`/`err` tied to 0 |

**Most likely cause of the failure.** CV32E40PX treats `issue_ready = 1` with `accept = 0` as a rejection even in cycles in which it does not assert `issue_valid` (for example when `illegal_forwarding_prevention` holds it back). Connected directly, Vicuna can show exactly this combination, and CV32E40PX then traps on a legal vector instruction.

The issue buffer described below forces `issue_ready` and `issue_resp` to 0 outside the accepting cycle (`issue_fire`), which hides this pattern. CV32E40PX has not been tested with the current integration.

## Hardware Modifications — Breaking the Combinational Loop

When the X-HEEP + Vicuna system was taken to synthesis, the direct feed-through of the CV-X-IF channels created a **combinational loop between the core and the coprocessor** (host `ready` depended on coprocessor `valid`, which in turn depended on host `valid`).

### Fix

Two one-entry buffers in `core_v_mini_mcu.sv.tpl` cut the combinational path:

- **Issue buffer** (`issue_buf_valid_q`, `issue_instr_q`, `issue_mode_q`, `issue_id_q`, `issue_rs_q`, `issue_rs_valid_q`). When the CPU raises `issue_valid` and the buffer is empty, the request is registered. In the next cycle Vicuna sees the registered request (`issue_valid` = buffer valid and CPU still valid). When Vicuna is ready, `issue_fire` completes the transfer on both sides in the same cycle and the buffer empties. Vicuna's `issue_resp` now depends only on registered inputs, which breaks the loop. It is passed to the CPU gated by `issue_fire`.
- **Result buffer** (`result_buf_valid_q`, `result_id_q`, `result_data_q`, ...). A pipeline register between Vicuna's result output and the CPU: Vicuna may deliver a new result when the buffer is empty or the CPU takes the buffered one in the same cycle (`result_ready = !result_buf_valid_q || host result_ready`), so the throughput stays one result per cycle.

This decouples the core and coprocessor handshakes, removing the loop and allowing the design to elaborate and synthesize.

Commit and memory channels are connected directly since do not take part in the loop.

| Item | Value |
| --- | --- |
| File(s) modified | `hw/core-v-mini-mcu/core_v_mini_mcu.sv.tpl` (Vicuna instance and XIF glue) |
| Technique | Pipeline registers / one-entry buffers on XIF issue and result |
| Effect | Breaks core ↔ coprocessor combinational loop |
| Added latency | 1 cycle per offloaded instruction on issue (request registered, accepted in the next cycle at the earliest). 1 cycle on the result path |

The added latency is included in all cycle counts of the [RVV profiling](rvv_profiling.md), since the whole SoC is simulated. It was not measured separately. Every vector instruction pays the issue cycle, which is part of the fixed per-instruction.

> **Open point.** The issue buffer is emptied only by `issue_fire`. It therefore assumes that once the CPU raises `issue_valid` it keeps it high, with the same request, until the instruction is accepted. CV32E40X does not guarantee this: its `issue_valid` includes `instr_valid` (`!kill_id && !halt_id`) and `ex_ready`, and its source notes that retraction is possible (`cv32e40x_id_stage.sv`, TODO near line 795). On a stall (`halt_id`, `ex_ready` low) the same instruction is offered again, so the buffer works; this is the case in the benchmarks, which are bit-exact. If the instruction is **killed** while buffered (interrupt, debug request), the stale buffered copy would be issued in place of the next instruction. Before using Vicuna with interrupts enabled, the buffer should be emptied (or reloaded) whenever `issue_valid` drops.