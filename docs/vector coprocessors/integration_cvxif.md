# Vicuna Vector Coprocessor — CV-X-IF Integration

> **Note:** Sections marked `[PLACEHOLDER]` require measured/verified data that is not yet available. They must be filled in before publication.

## Overview

Vicuna is a **RISC-V vector coprocessor** that adds RISC-V Vector (RVV) execution to a scalar X-HEEP core. It is attached to the core through the **Core-V eXtension Interface (CV-X-IF)** rather than being part of the core pipeline.

In this integration:

- The scalar core (CV32E40X) continues to fetch, decode, and retire instructions.
- Vector instructions that the core does not implement itself are **offloaded to Vicuna** over the CV-X-IF issue/result channels.
- The coprocessor owns the vector register file and the vector execution pipelines (vector load/store, ALU, MUL, slide, element).

### Role in X-HEEP

| Aspect | Description |
| --- | --- |
| Type | Vector coprocessor (RVV) |
| Attach point | CV-X-IF (issue / commit / result / memory channels) |
| Host core | CV32E40X (see [Core compatibility](#core-compatibility)) |
| Purpose | Provide vector acceleration for the SEAL-embedded workload |

## CV-X-IF Interface Connection

The interface used is **CV-X-IF version 0.7**.

The X-HEEP system wrapper forwards the host core's XIF channels to the coprocessor and back. The relevant connection points are:

| CV-X-IF channel | Direction | Purpose |
| --- | --- | --- |
| `issue` | core → coprocessor | Instruction request, operands, and accept/writeback response |
| `commit` | core → coprocessor | Commit / kill notification |
| `result` | coprocessor → core | Writeback result, exception, error/dbg flags |
| `memory` | core ↔ coprocessor | Memory request/response for vector loads and stores |

### Signal-level reference

> `[PLACEHOLDER]` — insert the full CV-X-IF signal table (issue, commit, result, memory) with direction and bit-widths as used in `hw/system/x_heep_system.sv.tpl`.

| Signal | Direction | Width | Description |
| --- | --- | --- | --- |
| `issue_valid` | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| `issue_ready` | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| `issue_resp.accept` | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| `result_valid` | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |
| `result_ready` | `[PLACEHOLDER]` | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

## Core Compatibility

> **The Vicuna integration works only with `cv32e40x`, not with `cv32e40px`.**

| Core | XIF version | Status | Reason |
| --- | --- | --- | --- |
| CV32E40X | 0.7 (older) | ✅ Supported | Handshake matches the coprocessor's implementation |
| CV32E40PX | Newer | ❌ Not supported | Different handshake semantics |

The two cores expose **different CV-X-IF handshake semantics**. In particular, the condition under which an instruction is considered *forwarded/accepted* is evaluated with different `valid`/`ready` combinations. Because Vicuna was built against the **0.7** handshake, the newer XIF handshake in `cv32e40px` is not compatible without an adapter or RTL changes.

### Handshake difference (summary)

| Behaviour | CV32E40X (XIF 0.7) | CV32E40PX (newer XIF) |
| --- | --- | --- |
| Instruction forwarded when | `[PLACEHOLDER]` (`valid`/`ready` condition) | `[PLACEHOLDER]` (`valid`/`ready` condition) |
| Result acceptance | `[PLACEHOLDER]` | `[PLACEHOLDER]` |

> `[PLACEHOLDER]` — document the exact `valid`/`ready` expressions for both cores.

## Hardware Modifications — Breaking the Combinational Loop

When the X-HEEP + Vicuna system was taken to synthesis, the direct feed-through of the CV-X-IF channels created a **combinational loop between the core and the coprocessor** (host `ready` depended on coprocessor `valid`, which in turn depended on host `valid`).

### Fix

Pipeline registers were inserted on the interface to cut the combinational path:

- A registered buffer on the **issue** path (captures the instruction and qualifies `issue_valid` / `issue_ready`).
- A registered buffer on the **result** path (captures the writeback and drives `result_valid` / `result_ready`).

This decouples the core and coprocessor handshakes, removing the loop and allowing the design to elaborate and synthesize.

| Item | Value |
| --- | --- |
| File(s) modified | `hw/system/x_heep_system.sv.tpl` |
| Technique | Pipeline registers / one-entry buffers on XIF issue and result |
| Effect | Breaks core ↔ coprocessor combinational loop |
| Added latency | `[PLACEHOLDER]` cycles per issue/result |

> `[PLACEHOLDER]` — confirm whether the added XIF latency affects throughput/cycle counts in the profiling results.

## Related Documents

- [FPGA synthesis and simulation](fpga_synthesis.md)
- [SEAL-embedded architecture](../../applications/seal-embedded/architecture.md)
