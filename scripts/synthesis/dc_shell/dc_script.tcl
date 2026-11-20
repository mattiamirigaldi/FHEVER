# Copyright 2022 OpenHW Group
# Solderpad Hardware License, Version 2.1, see LICENSE.md for details.
# SPDX-License-Identifier: Apache-2.0 WITH SHL-2.1
#
# Design Compiler flow for X-HEEP + Vicuna (top: core_v_mini_mcu), TSMC 65nm.
#
# Environment knobs:
#   CLK_PERIOD  system clock period in ns              (default 10)
#   DIAG_MODE   1 = keep hierarchy, per-block reports  (default 1)
#               0 = aggressive (retime, high effort)
#   ELAB_ONLY   1 = stop after elaborate/link/check_design (default 0)
#   X_EXT       CV32E40X XIF enable, must be 1 for Vicuna  (default 1)
#   COREV_PULP, FPU                                    (default 0)
#   USE_UPF     1 = load core-v-mini-mcu.dc.upf (default 0)
#   RUN_TAG     archive reports in sweep_<RUN_TAG> instead of output_<date>
#   KEEP_SHELL  1 = stay in dc_shell at the end instead of exiting (default 0)
#   DC_CORES    cores used by DC (default 16)
#   PRECOMPILED_DDC  read this elaborated ddc instead of analyze/elaborate
#   PATH_PROFILE 0 = skip per_block_path_profile.rpt (default 1, slow)
#   ARCHIVE     0 = do not copy reports to scripts/synthesis/reports (default 1)

proc env_or {name default} {
    if {[info exists ::env($name)] && $::env($name) ne ""} { return $::env($name) }
    return $default
}

set_host_options -max_cores [env_or DC_CORES 16]

set SET_LIBS ${SCRIPT_DIR}/set_libs.tcl
set CONSTRAINTS ${SCRIPT_DIR}/set_constraints.tcl

set DIAG_MODE  [env_or DIAG_MODE 1]
set ELAB_ONLY  [env_or ELAB_ONLY 0]
set X_EXT      [env_or X_EXT 1]
set COREV_PULP [env_or COREV_PULP 0]
set FPU        [env_or FPU 0]
set USE_UPF    [env_or USE_UPF 0]
puts "=== DIAG_MODE=$DIAG_MODE ELAB_ONLY=$ELAB_ONLY X_EXT=$X_EXT COREV_PULP=$COREV_PULP FPU=$FPU USE_UPF=$USE_UPF ==="

file mkdir ${REPORT_DIR}

remove_design -all
source ${SET_LIBS}

define_design_lib WORK -path ./work

# ---------------------------------------------------------------- read / elab
set_app_var hdlin_keep_signal_name all_driven
set PRECOMPILED_DDC [env_or PRECOMPILED_DDC ""]
if {$PRECOMPILED_DDC ne ""} {
    # reuse an elaborated design (same RTL, same parameters)
    puts "=== reading precompiled design $PRECOMPILED_DDC ==="
    read_ddc $PRECOMPILED_DDC
    current_design ${TOP_MODULE}
    link
} else {
    source ${READ_SOURCES}.tcl

    # edalize does not forward FuseSoC vlogparams to DC: pass them here.
    # Without X_EXT=1 the CV32E40X has no XIF and Vicuna is optimized away.
    elaborate ${TOP_MODULE} -parameters "X_EXT=${X_EXT},COREV_PULP=${COREV_PULP},FPU=${FPU}"
    # elaborate names the design <top>_<params>; restore the plain module name
    rename_design [current_design_name] ${TOP_MODULE}
    current_design ${TOP_MODULE}
    link

    check_design > ${REPORT_DIR}/check_design_elaborate.rpt
    write -f ddc -hierarchy -output ${REPORT_DIR}/precompiled.ddc
}

if {$ELAB_ONLY} {
    report_reference -hierarchy > ${REPORT_DIR}/reference_elab.rpt
    puts "=== ELAB_ONLY: stopping after elaboration ==="
    if {![env_or KEEP_SHELL 0]} { exit }
    return
}

if {$USE_UPF} {
    load_upf ../../../core-v-mini-mcu.dc.upf
}

source ${CONSTRAINTS}

check_timing          > ${REPORT_DIR}/check_timing_elaborate.rpt
report_disable_timing > ${REPORT_DIR}/disabled_arcs.rpt

# -------------------------------------------------------------- compile setup
set_clock_gating_style -minimum_bitwidth 3 -positive_edge_logic integrated:CKLNQD16LVT -control_point before

report_clocks -attributes -skew > ${REPORT_DIR}/clocks.rpt

if {$DIAG_MODE} {
    # Hierarchy preserved --> per-block area/timing attribution (incl. Vicuna).
    compile_ultra -no_autoungroup -no_boundary_optimization -timing -gate_clock
} else {
    set_critical_range [expr {0.15 * $PERIOD}] [current_design]
    compile_ultra -timing_high_effort_script -gate_clock -retime
    compile_ultra -incremental -timing_high_effort_script -gate_clock
}

check_design > ${REPORT_DIR}/check_design_compile.rpt
check_timing > ${REPORT_DIR}/check_timing_compile.rpt

# ====================================================================
#  TIMING REPORTS (pre-change_names so hierarchical names still resolve)
# ====================================================================
report_timing -path_type full_clock_expanded -delay max \
              -nworst 1 -max_paths 10 \
              -input_pins -nets -capacitance -transition_time \
              -significant_digits 3 \
              > ${REPORT_DIR}/timing_worst10.rpt

report_timing -path_type short -delay max \
              -nworst 1 -max_paths 200 \
              -significant_digits 3 \
              > ${REPORT_DIR}/timing_index200.rpt

report_timing -delay min -nworst 1 -max_paths 20 -path_type short \
              > ${REPORT_DIR}/timing_hold.rpt

report_timing -loop -max_paths 10 > ${REPORT_DIR}/timing_loop.rpt

# ---------------------------------------------------- per-block timing budget
set BLOCKS {cpu_subsystem_i \
            v_core \
            debug_subsystem_i \
            system_bus_i \
            memory_subsystem_i \
            ao_peripheral_subsystem_i \
            peripheral_subsystem_i}
if {$DIAG_MODE && [env_or PATH_PROFILE 1]} {
    source ${SCRIPT_DIR}/per_block_path_profile.tcl
}

# ------------------------------------------------------------- global reports
report_constraint -all_violators -verbose > ${REPORT_DIR}/constraint.rpt
report_area       -hier -nosplit          > ${REPORT_DIR}/area.rpt
report_resources  -hierarchy              > ${REPORT_DIR}/resources.rpt
report_clock_gating                       > ${REPORT_DIR}/clock_gating.rpt
report_power      -hier                   > ${REPORT_DIR}/power.rpt
report_qor                                > ${REPORT_DIR}/qor.rpt
report_reference  -hierarchy              > ${REPORT_DIR}/reference.rpt
if {[catch {source ${SCRIPT_DIR}/metrics_dc.tcl} err]} {
    puts "=== WARNING: metrics_dc.tcl failed: $err ==="
    catch {close $mf}
}

# ------------------------------------------------------------------- netlist
write -f ddc -hierarchy -output ${REPORT_DIR}/compiled.ddc

uniquify
change_names -rules verilog -hierarchy

write      -format verilog -hier -o ${REPORT_DIR}/netlist.v
write_sdc  -version 1.7 ${REPORT_DIR}/netlist.sdc

# --------------------------------------------------- archive (outside build/)
if {[env_or ARCHIVE 1]} {
set report_date [sh date +%Y_%m_%d_%H-%M]
set ARCHIVE_ROOT ${SCRIPT_DIR}/../reports

if {[info exists ::env(RUN_TAG)] && $::env(RUN_TAG) ne ""} {
    set DATED_REPORT_DIR ${ARCHIVE_ROOT}/sweep_$::env(RUN_TAG)
} else {
    set DATED_REPORT_DIR ${ARCHIVE_ROOT}/output_$report_date
}
sh rm -rf ${DATED_REPORT_DIR}
file mkdir ${DATED_REPORT_DIR}
sh cp -R ${REPORT_DIR} ${DATED_REPORT_DIR}

set LAST_REPORT_DIR ${ARCHIVE_ROOT}/last_output
sh rm -rf ${LAST_REPORT_DIR}
file mkdir ${LAST_REPORT_DIR}
sh cp -R ${REPORT_DIR} ${LAST_REPORT_DIR}
}

puts "=== synthesis done: [get_attribute [get_timing_paths -max_paths 1] slack] ns worst slack ==="

if {![env_or KEEP_SHELL 0]} { exit }
