# Writes ${REPORT_DIR}/metrics_dc.txt: one "key=value" per line, read by
# scripts/asic_eval/make_report.py. Sourced by dc_script.tcl after compile,
# before change_names (hierarchical names still resolve).

set mf [open ${REPORT_DIR}/metrics_dc.txt w]
proc m {k v} { upvar mf mf; puts $mf "$k=$v" }

catch { m dc_version [get_app_var sh_product_version] }
m top            [current_design_name]
m clk_period_ns  $PERIOD
m diag_mode      $DIAG_MODE
m x_ext          $X_EXT
m target_library [join $target_library " "]
m link_library   [join $link_library " "]

# area of a 2-input NAND (gate equivalent) in each target library
foreach_in_collection c [get_lib_cells -quiet */ND2D1] {
    m nand2_area.[get_object_name $c] [get_attribute $c area]
}

m n_flipflops [sizeof_collection [all_registers -edge_triggered]]
m n_latches   [sizeof_collection [all_registers -level_sensitive]]

# worst setup / hold path per clock group
foreach g {SYSTEM_CLK JTAG_CLK SPI_SLAVE_CLK} {
    if {![sizeof_collection [get_clocks -quiet $g]]} { continue }
    set p [get_timing_paths -delay max -max_paths 1 -group $g]
    if {[sizeof_collection $p]} {
        m setup.$g.slack      [get_attribute $p slack]
        m setup.$g.arrival    [get_attribute $p arrival]
        m setup.$g.startpoint [get_object_name [get_attribute $p startpoint]]
        m setup.$g.endpoint   [get_object_name [get_attribute $p endpoint]]
        # top-level blocks crossed by the path, in order
        set blocks {}
        foreach_in_collection pt [get_attribute $p points] {
            if {[catch {set n [get_object_name [get_attribute $pt object]]}]} { continue }
            set b [lindex [split $n "/"] 0]
            if {![string match "*/*" $n]} { set b "(port)" }
            if {[lindex $blocks end] ne $b} { lappend blocks $b }
        }
        m setup.$g.blocks [join $blocks " -> "]
        set cells 0
        foreach_in_collection pt [get_attribute $p points] {
            if {![catch {set o [get_attribute $pt object]}] && [get_attribute -quiet $o object_class] eq "pin" \
                && [get_attribute -quiet $o pin_direction] eq "out"} { incr cells }
        }
        m setup.$g.logic_levels $cells
    }
    set h [get_timing_paths -delay min -max_paths 1 -group $g]
    if {[sizeof_collection $h]} { m hold.$g.slack [get_attribute $h slack] }
}

close $mf
puts "=== metrics written to ${REPORT_DIR}/metrics_dc.txt ==="
