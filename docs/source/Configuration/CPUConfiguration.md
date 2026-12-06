# CPU Configuration

The CPU can be configured with the arguments in the make command. For example:

```bash
make mcu-gen CPU=cv32e40p
```

The currently available CPUs can be found in `hw/core-v-mini-mcu/cpu_subsystem.sv.tpl` and are:
- cv32e20
- cv32e40p
- cv32e40x
- cv32e40px

You can also specify the CPU configuration in the `mcu_cfg.hjson` file. The default is:

```
cpu_type: cv32e20
```

Furthermore, some CPUs admit extra configuration parameters. The cve2 CPU has the following:
- You can set the `RV32E` to `1'b0` or `1'b1` to enable or disable the RV32E extension.
- You can set the `RV32M` to any of the `rv32m_e` enumeral values to modify the RV32M extension configuration. You can find the possible values in the `hw/vendor/edge_group_polito_antv/rtl/cve2_pkg.sv` file.

The cv32e20 is [ANT-V](https://github.com/edge-group-polito/ANT-V) (vendored in `hw/vendor/edge_group_polito_antv`): the cve2 core with an optional subset of the RISC-V vector extension. It is set with two `make mcu-gen` parameters, which reach `cve2_top` through `core_v_mini_mcu_pkg`:
- `RV32VX=0` gives the scalar cve2; `RV32VX=1` enables the vector extension.
- `VLEN=<bits>` sets the length of each vector register (a power of two, e.g. 2048 or 4096). The 32 vector registers live in SRAM from `VRF_START_ADDR_FULL` (0x70000, the `vrf` linker section of `configs/seal_embedded.hjson`, 64 KiB), so 32 × VLEN/8 bytes must fit there.

```bash
make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 RV32VX=1 VLEN=2048
```

Vector software is built with `ARCH=rv32imczve32x_zicsr`. `sw/applications/antv_rvv_test` checks which vector instructions the configured core implements.

For example, to enable the RV32E extension and set the RV32M extension to `RV32MSlow`:

```
cpu_type: cv32e20

cve2_rv32e: 1'b1
cve2_rv32m: RV32MSlow
```