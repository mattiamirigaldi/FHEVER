# Extract area / timing / power metrics from a routed Vivado checkpoint.
#
# Usage:
#   vivado -mode batch -nojournal -nolog -source extract_metrics.tcl \
#          -tclargs <routed.dcp> <out_dir>
#
# Writes into <out_dir>:
#   util_flat.rpt          report_utilization (whole design)
#   util_hier_top.rpt      report_utilization -hierarchical (depth 4)
#   util_hier_cpu.rpt      report_utilization -hierarchical of cpu_subsystem_i
#                          (CVE2 / ANT-V core, incl. ANT-V's vector logic; depth 8)
#   timing_summary.rpt     report_timing_summary
#   clock_interaction.rpt  report_clock_interaction
#   timing_critical.rpt    detailed report of the critical sys-clock path(s)
#   timing_cpu.rpt         detailed report of CPU internal / boundary paths
#   power.rpt              report_power (vectorless)
#   metrics.json           machine-readable numbers used by make_report.py

set dcp  [lindex $argv 0]
set out  [lindex $argv 1]
set mode [expr {[llength $argv] > 2 ? [lindex $argv 2] : "routed"}]
file mkdir $out

open_checkpoint $dcp

# Synthesis-only mode (design did not place/route, e.g. it does not fit the
# device): only utilization reports, suffixed _SYNTH.
if {$mode eq "synth"} {
    report_utilization -file $out/util_flat_SYNTH.rpt
    report_utilization -hierarchical -hierarchical_depth 4 -file $out/util_hier_top_SYNTH.rpt
    set cpu [get_cells -quiet -hier -filter {NAME =~ "*/core_v_mini_mcu_i/cpu_subsystem_i"}]
    if {[llength $cpu]} { report_utilization -hierarchical -hierarchical_depth 8 -cells $cpu -file $out/util_hier_cpu_SYNTH.rpt }
    # Synthesis may re-parent logic (e.g. DSP-mapped multipliers) to the top
    # level; list the top-level cells so they can be attributed by name.
    array set c {}
    set ntop 0
    foreach x [get_cells -filter {PRIMITIVE_LEVEL != INTERNAL && NAME !~ "x_heep_system_i*" && NAME !~ "xilinx_clk_wizard_wrapper_i*"}] {
        incr ntop
        set k [lindex [split [get_property NAME $x] /] 0]
        regsub -all {\[\d+\]} $k {[*]} k
        incr c($k|[get_property PRIMITIVE_GROUP $x]|[get_property PRIMITIVE_SUBGROUP $x])
    }
    set fh [open $out/toplevel_cells_SYNTH.txt w]
    puts $fh "# Top-level leaf cells not inside x_heep_system_i or the clock wizard."
    puts $fh "# Format: <name prefix, indices collapsed>|<PRIMITIVE_GROUP>|<PRIMITIVE_SUBGROUP> <count>"
    puts $fh "TOPCELLS $ntop"
    foreach k [lsort [array names c]] { puts $fh "STRAY $k $c($k)" }
    close $fh
    puts "METRICS_DONE $out (synth)"
    exit 0
}

# ---------------------------------------------------------------- helpers
proc jstr {s} { return "\"[string map {\\ \\\\ \" \\\"} $s]\"" }
proc jnum {v} {
    if {$v eq "" || [string match -nocase "*inf*" $v]} { return "null" }
    return $v
}

# Effective minimum clock period implied by a path:
#   T_min = T * (R - slack) / R
# (R = path requirement; for full-cycle paths R = T so T_min = T - slack,
#  for half-cycle paths R = T/2 so T_min = T - 2*slack).
proc tmin_of {p T} {
    set s [get_property SLACK $p]
    set r [get_property REQUIREMENT $p]
    if {$s eq "" || $r eq "" || $r <= 0} { return "" }
    return [expr {$T * ($r - $s) / $r}]
}

proc path_json {p T} {
    if {[llength $p] == 0} { return "null" }
    set tm [tmin_of $p $T]
    set d [list]
    lappend d "\"slack_ns\": [jnum [get_property SLACK $p]]"
    lappend d "\"requirement_ns\": [jnum [get_property REQUIREMENT $p]]"
    lappend d "\"datapath_delay_ns\": [jnum [get_property DATAPATH_DELAY $p]]"
    lappend d "\"logic_delay_ns\": [jnum [get_property DATAPATH_LOGIC_DELAY $p]]"
    lappend d "\"net_delay_ns\": [jnum [get_property DATAPATH_NET_DELAY $p]]"
    lappend d "\"skew_ns\": [jnum [get_property SKEW $p]]"
    lappend d "\"logic_levels\": [jnum [get_property LOGIC_LEVELS $p]]"
    lappend d "\"tmin_ns\": [jnum $tm]"
    lappend d "\"startpoint\": [jstr [get_property STARTPOINT_PIN $p]]"
    lappend d "\"endpoint\": [jstr [get_property ENDPOINT_PIN $p]]"
    lappend d "\"start_clock\": [jstr [get_property STARTPOINT_CLOCK $p]]"
    lappend d "\"end_clock\": [jstr [get_property ENDPOINT_CLOCK $p]]"
    lappend d "\"exception\": [jstr [get_property EXCEPTION $p]]"
    # Subsystems (children of core_v_mini_mcu_i) traversed by the path, in order
    set hs [list]
    foreach c [get_cells -quiet -of_objects $p] {
        if {[regexp {core_v_mini_mcu_i/([^/]+)} [get_property NAME $c] -> h]} {
            if {[lindex $hs end] ne $h} { lappend hs $h }
        }
    }
    lappend d "\"subsystems\": [jstr [join $hs { -> }]]"
    return "{[join $d {, }]}"
}

# ---------------------------------------------------------------- reports
report_utilization -file $out/util_flat.rpt
report_utilization -hierarchical -hierarchical_depth 4 -file $out/util_hier_top.rpt

set cpu [get_cells -quiet -hier -filter {NAME =~ "*/core_v_mini_mcu_i/cpu_subsystem_i"}]
if {[llength $cpu]} { report_utilization -hierarchical -hierarchical_depth 8 -cells $cpu -file $out/util_hier_cpu.rpt }

report_timing_summary -max_paths 10 -report_unconstrained -file $out/timing_summary.rpt
report_clock_interaction -file $out/clock_interaction.rpt
report_power -file $out/power.rpt

# ---------------------------------------------------------------- timing
set clk [get_clocks -quiet clk_out1_*]
if {[llength $clk] != 1} {
    puts "ERROR: could not identify the system clock (clk_out1_*)"
    exit 1
}
set T [get_property PERIOD $clk]

# Enumerate the worst setup paths (one per endpoint) inside the system clock.
set NPATHS 5000
set ps [get_timing_paths -setup -from $clk -to $clk -max_paths $NPATHS -nworst 1 -unique_pins]
set tmax 0.0
set crit ""
set n_exc 0
set last_slack ""
foreach p $ps {
    set last_slack [get_property SLACK $p]
    if {[get_property EXCEPTION $p] ne ""} { incr n_exc; continue }
    set tm [tmin_of $p $T]
    if {$tm ne "" && $tm > $tmax} { set tmax $tm; set crit $p }
}
# The bound is exact if every path NOT enumerated (slack >= last_slack)
# implies T_min <= T - last_slack, which must be below the found T_min.
set complete [expr {[llength $ps] < $NPATHS || ($last_slack ne "" && ($T - $last_slack) < $tmax)}]

report_timing -of_objects $crit -file $out/timing_critical.rpt
report_timing -setup -from $clk -to $clk -max_paths 10 -nworst 1 -append -file $out/timing_critical.rpt

set wns_sys [get_timing_paths -setup -from $clk -to $clk -max_paths 1]
set whs_sys [get_timing_paths -hold  -from $clk -to $clk -max_paths 1]
set wns_all [get_timing_paths -setup -max_paths 1]
set whs_all [get_timing_paths -hold  -max_paths 1]

# Scope-specific paths
proc seq_in {cell} {
    return [get_cells -quiet -hier -filter "NAME =~ \"[get_property NAME $cell]/*\" && IS_SEQUENTIAL"]
}
set scopes [list]
foreach {name cell} [list cpu $cpu] {
    if {![llength $cell]} { continue }
    set seq  [seq_in $cell]
    # sequential cells outside the scope (start/end-point based definition)
    set oseq [get_cells -quiet -hier -filter "IS_SEQUENTIAL && NAME !~ \"[get_property NAME $cell]/*\""]
    set internal [get_timing_paths -quiet -setup -from $seq  -to $seq  -max_paths 1]
    set into     [get_timing_paths -quiet -setup -from $oseq -to $seq  -max_paths 1]
    set outof    [get_timing_paths -quiet -setup -from $seq  -to $oseq -max_paths 1]
    lappend scopes "[jstr $name]: {\"internal\": [path_json $internal $T], \"inbound\": [path_json $into $T], \"outbound\": [path_json $outof $T], \"n_seq_cells\": [llength $seq]}"
    foreach {lbl pp} [list INTERNAL $internal INBOUND $into OUTBOUND $outof] {
        if {[llength $pp]} {
            set fh [open $out/timing_$name.rpt a]; puts $fh "\n######## $name $lbl worst path"; close $fh
            report_timing -of_objects $pp -append -file $out/timing_$name.rpt
        }
    }
}

# Instances of ANT-V's extra RTL modules (its cve2_vector.core) in the netlist:
# presence check, 0 for the scalar CVE2. Informative: synthesis may flatten
# small modules into their parent.
set ANTV_MODULES {cve2_vrf_interface cve2_agu cve2_lsu_interface cve2_dmem_switch \
                  cve2_cs_registers_vec cve2_multdiv_fast_fracturable cve2_fracturable_adder}
set n_antv 0
foreach mod $ANTV_MODULES {
    incr n_antv [llength [get_cells -quiet -hier -filter "IS_PRIMITIVE == 0 && (REF_NAME =~ ${mod}* || ORIG_REF_NAME =~ ${mod}*)"]]
}

# ---------------------------------------------------------------- json
set fh [open $out/metrics.json w]
puts $fh "{"
puts $fh "  \"vivado_version\": [jstr [version -short]],"
puts $fh "  \"part\": [jstr [get_property PART [current_design]]],"
puts $fh "  \"sys_clock\": [jstr [get_property NAME $clk]],"
puts $fh "  \"sys_clock_period_ns\": $T,"
puts $fh "  \"n_antv_instances\": $n_antv,"
puts $fh "  \"fmax\": {\"tmin_ns\": $tmax, \"fmax_mhz\": [expr {$tmax > 0 ? 1000.0 / $tmax : "null"}], \"paths_examined\": [llength $ps], \"paths_with_exceptions_skipped\": $n_exc, \"bound_complete\": [expr {$complete ? "true" : "false"}]},"
puts $fh "  \"critical_path\": [path_json $crit $T],"
puts $fh "  \"wns_sys\": [path_json $wns_sys $T],"
puts $fh "  \"whs_sys\": [path_json $whs_sys $T],"
puts $fh "  \"wns_all\": [path_json $wns_all $T],"
puts $fh "  \"whs_all\": [path_json $whs_all $T],"
puts $fh "  \"scopes\": {[join $scopes {, }]}"
puts $fh "}"
close $fh
puts "METRICS_DONE $out/metrics.json"
