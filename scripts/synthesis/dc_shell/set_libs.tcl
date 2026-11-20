# TSMC 65nm LP libraries for X-HEEP (+ Vicuna) synthesis.
# Paths are relative to the FuseSoC build directory:
#   build/openhwgroup.org_systems_core-v-mini-mcu_0/asic_synthesis-design_compiler
set TSMC65_DIR    ../../../hw/asic/tsmc65
set STD_CELLS_DIR ${TSMC65_DIR}/std-cells/db
set PADS_DIR      ${TSMC65_DIR}/pads/db
set MEMORIES_DIR  ${TSMC65_DIR}/symlinks/MEMORIES/DB

# standard cells: SVT + LVT, worst-case corner (1.08 V, 125 C)
set DB_STDCELLS [list ${STD_CELLS_DIR}/tcbn65lpwc.db \
                      ${STD_CELLS_DIR}/tcbn65lplvtwc.db]

foreach f $DB_STDCELLS {
    if {![file exists $f]} { error "missing standard-cell library: $f" }
}

# IO pads (PDUW0204CDG used by hw/asic/tsmc65/rtl/tsmc65_pad_cell_*.sv)
set DB_PADS [glob -directory $PADS_DIR -- "tpdn65lpnv2od3wc*.db"]

# SRAM macros used by hw/asic/tsmc65/rtl/sram_wrapper.sv, same corner as std cells
set DB_MEMORIES [glob -directory $MEMORIES_DIR -- "ts1n65lpll*_ss1p08v125c.db"]

# target_library: what DC maps logic into
set target_library $DB_STDCELLS

# link_library: everything needed to resolve references
set link_library "* $DB_STDCELLS $DB_PADS $DB_MEMORIES"

puts "=== STD CELLS : $DB_STDCELLS"
puts "=== PADS      : $DB_PADS"
puts "=== MEMORIES  : $DB_MEMORIES"
