# Testing Vicuna in X-HEEP

This guide covers configuring, building, and testing the Vicuna coprocessor inside X-HEEP.

## 1. Build & Simulate

**Generate MCU System:**
```bash
make mcu-gen CPU=cv32e40x MEMORY_BANKS=16

```

> ⚠️ **Note:** Currently, **only `cv32e40x` works**. The `cv32e40px` core hangs after forwarding the instructions.

**Build Verilator Model:**
Enable the CV-XIF interface during the simulation build:

```bash
make verilator-sim JOBS=8 FUSESOC_PARAM="--X_EXT=1"

```

---

## 2. Test Applications

### `example-vicuna`

A simple standalone C test using RISC-V vector intrinsics to perform a basic multiply-accumulate operation over an array.

### `vicuna_test`

Vector extension tests adapted from the original [Vicuna project](https://github.com/vproc/vicuna/tree/main/test).

* **`vaadd_8.S`**: Assembly test performing 8-bit vector addition (load, add 1 via `vaadd.vx`, store, return).
* **Integration Notes**:
* **C/C++ Entry Point:** X-HEEP expects a C/C++ entry point. Assembly tests are linked with a C `main.c` function.
* **Cache Removal:** Original `spill_cache` routines were removed since X-HEEP lacks a cache hierarchy.

---

## 3. Vicuna Integration in X-HEEP

Key architectural changes made for this integration:

* Integrated VICUNA directly inside `x_heep_system.sv.tpl`.
* Removed the `if_xif` interface from X-HEEP top-level ports.
* Instantiated `host_xif` (`if_xif`) and `vcore_xif` (`vproc_xif`) internally.
* **Explicitly set `X_NUM_RS=3**` on the interfaces to match standard CV-XIF expectations of the `cv32e40px` core.
* Adjusted `testharness.sv` to reflect these changes.

---

## 4. Next Steps / TODO

* **Evaluate Integration Level:** Decide whether to keep VICUNA internal to X-HEEP or create a new wrapper (check synthesis targets, similar to how the FPU is handled in `testharness.sv`).
* **Evaluate `cve2` with XIF:** The `cve2` core does not support RS3 (3 source registers). We must determine if RS3 is strictly required for `seal_embedded`.
* **Further Testing:** Continue debugging the `cv32e40px` stall issue.

