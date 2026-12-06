# antv_rvv_test

Checks which RISC-V vector (RVV 1.0) instructions the [ANT-V](../../../hw/vendor/edge_group_polito_antv/README.md) core in `cpu_subsystem` implements, against a scalar golden model. It covers:

- ANT-V's documented subset (its README, §3–4): `vsetvli`/`vsetivli`/`vsetvl`, the vector CSRs, unit-stride and strided loads and stores, add/sub, mul, logical, min/max, `vmacc`, `vmv`, slides, SEW 8/16/32;
- every instruction the vectorized SEAL-Embedded encryption uses ([SEAL_embedded_rvv/kernels](../SEAL_embedded_rvv/kernels)), marked `[SEAL]`, in the same form (operands, immediates, strides), and SEAL's `poly_add_mod` kernel, strip-mined over n = 1000.

Element-wise e32 instructions run twice: one full register (m1, vl = VLMAX) and a register group with a partial vector (m4, vl = VLMAX − 3). The words after vl must stay untouched. An unimplemented instruction raises an illegal-instruction exception, which the test catches and reports as `UNSUPPORTED` with the instruction word. The test prints each name before it runs, so a hang shows which instruction caused it.

## Run

```bash
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048     # or VLEN=4096
make verilator-sim
make app PROJECT=antv_rvv_test TARGET=sim ARCH=rv32imczve32x_zicsr COMPILER_FLAGS=-DANTV_VLEN=2048
build/openhwgroup.org_systems_core-v-mini-mcu_0/sim-verilator/Vtestharness +firmware=sw/build/main.hex
```

The report is written to `uart0.log`. The exit code is 0 only if every test passes. One run takes about 40 M cycles, roughly 35 minutes in Verilator, mostly spent printing.

| Define | Default | Meaning |
|---|---|---|
| `ANTV_VLEN` | 0 | Expected VLEN in bits. 0 takes it from the core (`vsetvli` with AVL = ~0, e32, m1). |
| `ANTV_TEST_VSSE32` | 0 | 1 runs the `vsse32.v` test. It is skipped by default because on ANT-V rev 6981616 the second element goes to a wrong address, and X-HEEP's bus model then stops the simulation. |

On the scalar core (`RV32VX=0`) the test stops at the first `vsetvli`, prints "no vector unit (RV32VX = 0)" and exits with 1.

## Results on ANT-V rev 6981616

Measured on 2026-12-06 with Verilator 4.210, with the vendored ANT-V as is (`ANTV_TEST_VSSE32=0`).

| Configuration | PASS | FAIL | UNSUPPORTED | SKIPPED |
|---|---|---|---|---|
| CVE2 (`RV32VX=0`) | – | – | – | – (no vector unit, exit 1) |
| VLEN2048 | 64 | 31 | 18 | 2 |
| VLEN4096 | 64 | 31 | 18 | 2 |

Both VLENs give the same result.

**Work:**
- `vsetvli` with an AVL register, every SEW and LMUL (including VLMAX < AVL < 2 VLMAX, which gives ceil(AVL/2)), and `vsetivli`;
- `vle32`/`vse32` and `vlse32`;
- `vadd.vv/.vx`, `vmul.vv/.vx`, `vminu`, `vmin`, `vmaxu`, `vmax`, `vand`, `vor.vv/.vx`, `vxor.vv/.vx`, `vmacc.vv/.vx`, `vmv.v.v/.x/.i`, `vslideup.vx/.vi`, and `vadd.vv` with LMUL 1, 2, 4 and 8.

**Do not work.** Instructions used by the SEAL encryption are in bold.

| Instruction | Result | Cause (file in `hw/vendor/edge_group_polito_antv/rtl`) |
|---|---|---|
| **`vsetvli rd, x0`** (VLMAX) | vl = 0 | The decoder raises `vl_max_o`, but `cve2_core.sv:596` leaves it unconnected and the vl logic uses rs1 = x0 = 0 as AVL. SEAL_embedded_rvv works around it (`rvv_vlmax()` in `kernels/rvv.h` uses AVL = ~0). |
| **`vsub.vv`, `vsub.vx`** | operands reversed: vs1 − vs2, rs1 − vs2 | The ALU computes operand a − operand b, with vs1/rs1 on a and vs2 on b (`cve2_decoder.sv:1808–1817`). |
| **`poly_add_mod`** kernel | wrong | Caused by `vsub`. |
| **`vsse32.v`** | second element to a wrong address (e.g. `0xffffff50`) | For `OPCODE_STORE_V` the address adder is set up only for unit-stride stores (`cve2_decoder.sv:1741–1747`); `OPCODE_LOAD_V` sets it up for every load. |
| **`vrsub.vx/.vi`, `vmulhu.vv/.vx`, `vsrl.vi`, `vid.v`, `vrgather.vv`** | illegal instruction | Not implemented (not in ANT-V's list either). |
| `vsetvl`, `csrr vl`/`vtype`/`vlenb` | illegal instruction | Not implemented, although ANT-V's README lists them. |
| `vadd.vi`, `vor.vi`, `vxor.vi` | immediate zero-extended (−7 → 25) | They select `IMM_A_Z` instead of the sign-extended `IMM_A_V` that `vmv.v.i` uses (`cve2_decoder.sv:1806, 1833, 1849, 1865`). `vand.vi` passes only because the test uses a positive immediate. |
| `vslidedown.vx/.vi` | elements whose source index is ≥ VLMAX are not zeroed | Not investigated. |
| SEW 8 and 16: `vle`/`vse`, `vadd`, `vsub`, `vmul`, `vminu` | wrong elements | Not investigated; SEAL uses SEW 32 only. |
| scalar `mul`/`mulhu`/`divu`/`remu` after an e8/e16 `vsetvli` | wrong | `cve2_id_stage.sv:553–575` replicates the multiplier operands by `vsew` for scalar instructions too (it is not qualified by `varith_op`). The test restores e32 after every e8/e16 block, so the other tests are not affected. |


## Candidate fixes

[`antv_fixes.patch`](antv_fixes.patch) fixes five of the issues above: `vsetvli rd, x0`, `vsub`, `vsse32`, the `.vi` immediates and the scalar multiplier after e8/e16. It applies to `hw/vendor/edge_group_polito_antv` but is not applied. The file header describes each fix.

| VLEN2048 model | PASS | FAIL | UNSUPPORTED | SKIPPED |
|---|---|---|---|---|
| ANT-V rev 6981616 | 64 | 31 | 18 | 2 |
| with `antv_fixes.patch`, `ANTV_TEST_VSSE32=1` | 83 | 14 | 18 | 0 |

With the patch, every SEAL instruction that ANT-V implements passes, and so does the `poly_add_mod` kernel. For the SEAL encryption, only the five unimplemented instructions remain (`vmulhu`, `vrgather`, `vid`, `vrsub`, `vsrl`). The remaining FAILs are `vslidedown` and SEW 8/16.

Two side effects: the `vsub` fix adds a 2:1 multiplexer on the ALU operand path (its timing cost was not evaluated), and it also swaps the operands of ANT-V's custom `xvsub`.

To try the patch:

```bash
cd hw/vendor/edge_group_polito_antv && patch -p1 < ../../../sw/applications/antv_rvv_test/antv_fixes.patch
```

To keep it, move it to `hw/vendor/patches/edge_group_polito_antv/`, so that `util/vendor.py` applies it again after every update.
