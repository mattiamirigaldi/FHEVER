# =====================================================================
#  path_profile.tcl  --  per-block critical-path attribution for DC
#
#  A DC timing path object always carries the COMPLETE path from its real
#  startpoint, so we profile by walking the point list and attributing
#  each incremental delay to whichever block owns that pin.
#
#  Endpoint-ranked lists (-nworst 1) return ONE path per endpoint, so
#  alternative routes to the same flop are invisible. We build a pool
#  from several queries and group by MODULE SIGNATURE instead.
#
#  Sections:
#    1  global worst path, broken down by block
#    2  distinct module routes (delay / slack / count / spread)
#    3  per-block worst path
#    4  block contribution summary
#    5  gate-level trace of the top routes
#
#  Produces: $REPORT_FILE   (default per_block_path_profile.rpt)
#  Source after compile_ultra / read_ddc + link, before change_names.
# =====================================================================

# BLOCKS is set by dc_script.tcl before sourcing; fallback below.
if {![info exists BLOCKS]} {
    set BLOCKS {cpu_subsystem_i v_core}
}

if {![info exists REPORT_FILE]} {
    set REPORT_FILE ${REPORT_DIR}/per_block_path_profile.rpt
}

set POOL_NWORST     12
set POOL_MAXPATHS  800
set PER_BLOCK_NW     4
set PER_BLOCK_MAX   60
set TOP_SIGNATURES  10     ;# routes listed in section 2
set TOP_TRACES       3     ;# routes traced gate-by-gate in section 5

# ----------------------------------------------------------- helpers

proc tp_name {pt} {
    if {[catch {set o [get_attribute $pt object]}]} { return "" }
    if {[catch {set n [get_object_name $o]}]}       { return "" }
    return $n
}
proc tp_arr {pt} {
    if {[catch {set a [get_attribute $pt arrival]}]} { return "" }
    return $a
}
proc short_of {b} { return [lindex [split $b "/"] end] }

proc owner_of {name blocks} {
    set best ""
    foreach b $blocks {
        if {[string match "${b}/*" $name] && [string length $b] > [string length $best]} {
            set best $b
        }
    }
    return $best
}

proc sub_of {name blk} {
    set rest [string range $name [expr {[string length $blk] + 1}] end]
    set i [string first "/" $rest]
    if {$i < 0} { return "(block top)" }
    set head [string range $rest 0 [expr {$i - 1}]]
    if {[regexp {^U[0-9]+$} $head]} { return "(block top)" }
    return $head
}

# library cell type behind a pin name like "a/b/U123/ZN"
proc cell_ref {pinname} {
    set i [string last "/" $pinname]
    if {$i < 0} { return "" }
    set cn [string range $pinname 0 [expr {$i - 1}]]
    if {[catch {set c [get_cells -quiet $cn]}]} { return "" }
    if {[sizeof_collection $c] == 0} { return "" }
    if {[catch {set r [get_attribute [index_collection $c 0] ref_name]}]} { return "" }
    return $r
}

# -------------------------------------------------- the core profiler
proc profile_path {pathobj blocks nsVar gatesVar entryVar exitVar subVar} {
    upvar 1 $nsVar ns  $gatesVar gates  $entryVar entry  $exitVar exit  $subVar subns

    # the caller's variable may be a leftover SCALAR; array unset won't clear it
    catch {unset ns}    ; array set ns    {}
    catch {unset gates} ; array set gates {}
    catch {unset entry} ; array set entry {}
    catch {unset exit}  ; array set exit  {}
    catch {unset subns} ; array set subns {}

    set pts [get_attribute $pathobj points]
    set prev ""
    foreach_in_collection pt $pts {
        set nm [tp_name $pt]
        set a  [tp_arr  $pt]
        if {$nm eq "" || $a eq ""} { continue }
        if {$prev eq ""} { set prev $a ; continue }

        set d   [expr {$a - $prev}]
        set own [owner_of $nm $blocks]
        set key [expr {$own eq "" ? "(top)" : $own}]

        if {![info exists ns($key)]} { set ns($key) 0.0 ; set gates($key) 0 }
        set ns($key) [expr {$ns($key) + $d}]
        incr gates($key)

        if {![info exists entry($key)]} { set entry($key) [list $nm $prev] }
        set exit($key) [list $nm $a]

        if {$own ne ""} {
            set s "$own|[sub_of $nm $own]"
            if {![info exists subns($s)]} { set subns($s) 0.0 }
            set subns($s) [expr {$subns($s) + $d}]
        }
        set prev $a
    }
}

proc path_total {pathobj} {
    set pts [get_attribute $pathobj points]
    set n [sizeof_collection $pts]
    if {$n < 2} { return 0.0 }
    set a0 [tp_arr [index_collection $pts 0]]
    set aN [tp_arr [index_collection $pts [expr {$n-1}]]]
    if {$a0 eq "" || $aN eq ""} { return 0.0 }
    return [expr {$aN - $a0}]
}

# module signature + the ordered list of full block names
proc sig_of {entryVar {fullVar ""}} {
    upvar 1 $entryVar entry
    if {$fullVar ne ""} { upvar 1 $fullVar full }
    set lst {}
    foreach k [array names entry] {
        if {$k eq "(top)"} { continue }
        lappend lst [list $k [lindex $entry($k) 1]]
    }
    set full {}
    if {![llength $lst]} { return "(top only)" }
    set out {}
    foreach e [lsort -real -index 1 $lst] {
        lappend out  [short_of [lindex $e 0]]
        lappend full [lindex $e 0]
    }
    return [join $out " -> "]
}

# ---------------------------------------------------------- printers

proc path_hdr {fh pathobj label} {
    puts $fh "$label"
    puts $fh [format "  start   : %s" [get_object_name [get_attribute $pathobj startpoint]]]
    puts $fh [format "  end     : %s" [get_object_name [get_attribute $pathobj endpoint]]]
    puts $fh [format "  slack   : %.3f    arrival: %.3f    logic span: %.3f" \
                     [get_attribute $pathobj slack] [get_attribute $pathobj arrival] \
                     [path_total $pathobj]]
}

proc dump_profile {fh pathobj blocks} {
    profile_path $pathobj $blocks pns pgates pentry pexit psub
    set tot [path_total $pathobj]
    if {$tot <= 0} { set tot 1.0 }

    puts $fh ""
    puts $fh [format "  %-42s %9s %7s %7s" "SEGMENT" "ns" "%" "gates"]
    puts $fh "  [string repeat - 70]"
    set pairs {}
    foreach k [array names pns] { lappend pairs [list $k $pns($k)] }
    foreach p [lsort -real -decreasing -index 1 $pairs] {
        set k [lindex $p 0] ; set v [lindex $p 1]
        puts $fh [format "  %-42s %9.3f %6.1f%% %7d" $k $v [expr {100.0*$v/$tot}] $pgates($k)]
    }
    puts $fh "  [string repeat - 70]"
    puts $fh [format "  %-42s %9.3f" "TOTAL" $tot]

    puts $fh ""
    puts $fh "  entry / exit pins per block (in path order):"
    set lst {}
    foreach k [array names pentry] {
        if {$k eq "(top)"} { continue }
        lappend lst [list $k [lindex $pentry($k) 1]]
    }
    foreach ee [lsort -real -index 1 $lst] {
        set k [lindex $ee 0]
        puts $fh [format "    %-38s in  @%7.3f  %s" $k [lindex $pentry($k) 1] [lindex $pentry($k) 0]]
        puts $fh [format "    %-38s out @%7.3f  %s" ""  [lindex $pexit($k)  1] [lindex $pexit($k)  0]]
    }

    set subpairs {}
    foreach s [array names psub] { lappend subpairs [list $s $psub($s)] }
    if {[llength $subpairs]} {
        puts $fh ""
        puts $fh "  sub-hierarchy inside blocks:"
        foreach p [lsort -real -decreasing -index 1 $subpairs] {
            set v [lindex $p 1]
            if {$v < 0.05} { continue }
            foreach {b s} [split [lindex $p 0] "|"] { break }
            puts $fh [format "    %-30s %-22s %8.3f" $b $s $v]
        }
    }
}

# ---- gate-by-gate trace, grouped by block, + cell-type histogram ----
proc dump_trace {fh pathobj blocks} {
    set pts [get_attribute $pathobj points]
    set prev ""
    set curown "###"
    catch {unset hist} ; array set hist {}
    catch {unset bsum} ; array set bsum {}

    puts $fh [format "    %8s %7s  %-18s %s" "ARRIVAL" "INCR" "CELL" "PIN"]
    puts $fh "    [string repeat - 100]"

    foreach_in_collection pt $pts {
        set nm [tp_name $pt] ; set a [tp_arr $pt]
        if {$nm eq "" || $a eq ""} { continue }
        set inc [expr {$prev eq "" ? 0.0 : $a - $prev}]
        set prev $a

        set own [owner_of $nm $blocks]
        set lbl [expr {$own eq "" ? "(top level)" : $own}]
        if {$lbl ne $curown} {
            puts $fh ""
            puts $fh "    ===== $lbl ====="
            set curown $lbl
        }

        set rf [cell_ref $nm]
        if {$rf ne ""} {
            set hk "$lbl|$rf"
            if {![info exists hist($hk)]}  { set hist($hk) 0 ; set bsum($hk) 0.0 }
            incr hist($hk)
            set bsum($hk) [expr {$bsum($hk) + $inc}]
        }
        puts $fh [format "    %8.3f %7.3f  %-18s %s" $a $inc $rf $nm]
    }

    puts $fh ""
    puts $fh "    cell-type histogram (count and total ns, worst first):"
    puts $fh [format "      %-40s %-18s %5s %9s" "BLOCK" "CELL" "N" "ns"]
    puts $fh "      [string repeat - 78]"
    set hp {}
    foreach k [array names hist] { lappend hp [list $k $hist($k) $bsum($k)] }
    set n 0
    foreach h [lsort -real -decreasing -index 2 $hp] {
        incr n ; if {$n > 25} { break }
        foreach {bb rr} [split [lindex $h 0] "|"] { break }
        puts $fh [format "      %-40s %-18s %5d %9.3f" $bb $rr [lindex $h 1] [lindex $h 2]]
    }
}

# --------------------------------------------- signature pool builder
catch {unset SIG_N}      ; array set SIG_N      {}
catch {unset SIG_SLACKS} ; array set SIG_SLACKS {}
catch {unset SIG_BEST}   ; array set SIG_BEST   {}   ;# {slack delay start end breakdown blocklist}
catch {unset SIG_SEEN}   ; array set SIG_SEEN   {}

proc absorb {coll blocks} {
    global SIG_N SIG_SLACKS SIG_BEST SIG_SEEN
    foreach_in_collection p $coll {
        set st [get_object_name [get_attribute $p startpoint]]
        set ep [get_object_name [get_attribute $p endpoint]]
        set s  [get_attribute $p slack]
        set dl [path_total $p]
        profile_path $p $blocks ans agates aentry aexit asub
        set sg [sig_of aentry afull]

        set key "$st|$ep|[format %.4f $dl]|$sg"
        if {[info exists SIG_SEEN($key)]} { continue }
        set SIG_SEEN($key) 1

        if {![info exists SIG_N($sg)]} { set SIG_N($sg) 0 ; set SIG_SLACKS($sg) {} }
        incr SIG_N($sg)
        lappend SIG_SLACKS($sg) $s

        set pairs {}
        foreach k [array names ans] {
            if {$k eq "(top)"} { continue }
            lappend pairs [list $k $ans($k)]
        }
        set bd {}
        foreach q [lsort -real -decreasing -index 1 $pairs] {
            lappend bd [format "%s:%.3f" [short_of [lindex $q 0]] [lindex $q 1]]
        }
        if {![info exists SIG_BEST($sg)] || $s < [lindex $SIG_BEST($sg) 0]} {
            set SIG_BEST($sg) [list $s $dl $st $ep [join $bd " "] $afull]
        }
    }
}

# re-fetch a route's worst path (so we don't hold stale path objects)
proc refetch_path {st ep blks} {
    set cmd [list get_timing_paths -delay max -nworst 1 -max_paths 1]
    if {[sizeof_collection [get_ports -quiet $st]]} {
        lappend cmd -from [get_ports $st]
    } elseif {[sizeof_collection [get_pins -quiet $st]]} {
        lappend cmd -from [get_pins $st]
    }
    if {[sizeof_collection [get_pins -quiet $ep]]} {
        lappend cmd -to [get_pins $ep]
    } elseif {[sizeof_collection [get_ports -quiet $ep]]} {
        lappend cmd -to [get_ports $ep]
    }
    foreach b $blks {
        set pp [get_pins -quiet ${b}/*]
        if {[sizeof_collection $pp]} { lappend cmd -through $pp }
    }
    if {[catch {set r [eval $cmd]}]} { return "" }
    if {[sizeof_collection $r] == 0} { return "" }
    return [index_collection $r 0]
}

# ===================================================================
#  REPORT
# ===================================================================
set fh [open ${REPORT_FILE} w]
puts $fh "================================================================="
puts $fh " PER-BLOCK CRITICAL PATH ATTRIBUTION"
puts $fh " design: [current_design_name]"
puts $fh "================================================================="

# ---- 1. global worst path ------------------------------------------
puts $fh "\n\n##### 1. GLOBAL WORST PATH #####\n"
set gw [get_timing_paths -delay max -nworst 1 -max_paths 1]
if {[sizeof_collection $gw]} {
    set gp [index_collection $gw 0]
    path_hdr $fh $gp "global worst:"
    dump_profile $fh $gp $BLOCKS
} else {
    puts $fh "  (no paths found)"
}
flush $fh

# ---- 2. distinct MODULE ROUTES -------------------------------------
puts $fh "\n\n##### 2. DISTINCT MODULE ROUTES #####"
puts $fh "\n  DELAY = logic span of this route's worst path (ns)"
puts $fh "  SLACK = that path's slack (0.000 = on the critical path)"
puts $fh "  PATHS = how many distinct paths share this route"
puts $fh "  DELTA = slack spread across them (small = whole route is tight)\n"

puts "  building path pool ..."
absorb [get_timing_paths -delay max -nworst $POOL_NWORST -max_paths $POOL_MAXPATHS] $BLOCKS
foreach b $BLOCKS {
    if {![sizeof_collection [get_cells -quiet $b]]} { continue }
    absorb [get_timing_paths -through [get_pins -quiet ${b}/*] -delay max \
            -nworst $PER_BLOCK_NW -max_paths $PER_BLOCK_MAX] $BLOCKS
}

set sigs {}
foreach sg [array names SIG_N] { lappend sigs [list $sg [lindex $SIG_BEST($sg) 0]] }
set sigs [lsort -real -index 1 $sigs]

puts $fh [format "  %3s %8s %8s %7s %8s  %s" "#" "DELAY" "SLACK" "PATHS" "DELTA" "ROUTE"]
puts $fh "  [string repeat - 100]"
set i 0
foreach se $sigs {
    incr i
    if {$i > $TOP_SIGNATURES} { break }
    set sg [lindex $se 0]
    set sl [lsort -real $SIG_SLACKS($sg)]
    puts $fh [format "  %3d %8.3f %8.3f %7d %8.3f  %s" \
        $i [lindex $SIG_BEST($sg) 1] [lindex $sl 0] $SIG_N($sg) \
        [expr {[lindex $sl end] - [lindex $sl 0]}] $sg]
    puts $fh [format "      %s" [lindex $SIG_BEST($sg) 4]]
    puts $fh [format "      %s  ->  %s" [lindex $SIG_BEST($sg) 2] [lindex $SIG_BEST($sg) 3]]
    puts $fh ""
}

puts $fh "\n  --- narrative ---"
set i 0
foreach se $sigs {
    incr i
    if {$i > $TOP_SIGNATURES} { break }
    set sg [lindex $se 0]
    set sl [lsort -real $SIG_SLACKS($sg)]
    set mn [lindex $sl 0] ; set d [expr {[lindex $sl end] - $mn}]
    if {$SIG_N($sg) == 1} {
        puts $fh [format "  1 path on route %s: delay %.3f ns, slack %.3f (isolated)." \
                         $sg [lindex $SIG_BEST($sg) 1] $mn]
    } else {
        set verdict [expr {$d < 0.15 ? "a TIGHT cluster - fixing one path will not help" \
                                     : "somewhat spread out"}]
        puts $fh [format "  %d paths on route %s: worst delay %.3f ns, worst slack %.3f, spread %.3f ns - %s." \
                         $SIG_N($sg) $sg [lindex $SIG_BEST($sg) 1] $mn $d $verdict]
    }
}
flush $fh

# ---- 3. per block: its own worst path -------------------------------
puts $fh "\n\n##### 3. PER-BLOCK WORST PATH #####"
foreach b $BLOCKS {
    puts $fh "\n-----------------------------------------------------------------"
    puts $fh "BLOCK: $b"
    puts $fh "-----------------------------------------------------------------"
    if {![sizeof_collection [get_cells -quiet $b]]} {
        puts $fh "  ABSENT (ungrouped or renamed)" ; continue
    }
    set tp [get_timing_paths -through [get_pins -quiet ${b}/*] \
            -delay max -nworst 1 -max_paths 1]
    if {![sizeof_collection $tp]} { puts $fh "  no paths through this block" ; continue }
    set bp [index_collection $tp 0]
    path_hdr $fh $bp "worst path THROUGH this block:"
    puts $fh "  NOTE: this may be a DIFFERENT route to the same endpoint as the"
    puts $fh "        global worst path - see section 2 for the route breakdown."
    dump_profile $fh $bp $BLOCKS
    set nc [sizeof_collection [get_cells -quiet -hier * \
              -filter "full_name =~ ${b}/* && is_hierarchical == false"]]
    puts $fh [format "\n  total leaf cells in block: %d" $nc]
    flush $fh
}

# ---- 4. block contribution summary ----------------------------------
puts $fh "\n\n##### 4. BLOCK CONTRIBUTION SUMMARY #####\n"
puts $fh "  MAX_SEG  = largest delay this block contributes to ANY path"
puts $fh "  ON_WORST = ns this block contributes to the GLOBAL worst path"
puts $fh "  (large MAX_SEG + small ON_WORST = slow but not limiting)\n"
puts $fh [format "  %-42s %10s %10s %8s" "BLOCK" "MAX_SEG" "ON_WORST" "CELLS"]
puts $fh "  [string repeat - 76]"
flush $fh

if {[sizeof_collection $gw]} {
    profile_path [index_collection $gw 0] $BLOCKS gwns gwg gwe gwx gws
}
foreach b $BLOCKS {
    if {![sizeof_collection [get_cells -quiet $b]]} {
        puts $fh [format "  %-42s %10s %10s %8s" $b "ABSENT" "-" "-"] ; continue
    }
    puts "  profiling $b ..."
    set maxseg 0.0
    foreach_in_collection pp [get_timing_paths -through [get_pins -quiet ${b}/*] \
                              -delay max -nworst 2 -max_paths 40] {
        profile_path $pp $BLOCKS s4ns s4g s4e s4x s4s
        if {[info exists s4ns($b)] && $s4ns($b) > $maxseg} { set maxseg $s4ns($b) }
    }
    set onworst 0.000
    if {[info exists gwns($b)]} { set onworst $gwns($b) }
    set nc [sizeof_collection [get_cells -quiet -hier * \
              -filter "full_name =~ ${b}/* && is_hierarchical == false"]]
    puts $fh [format "  %-42s %10.3f %10.3f %8d" $b $maxseg $onworst $nc]
    flush $fh
}

# ---- 5. gate-level trace of the top routes --------------------------
puts $fh "\n\n##### 5. GATE-LEVEL TRACE OF THE TOP $TOP_TRACES ROUTES #####"
puts $fh "\n  Every cell on each route's worst path, with arrival, incremental"
puts $fh "  delay and library cell type, grouped by block. A long run of the"
puts $fh "  same adder cell (FA1D/HA1D) is a ripple chain; alternating"
puts $fh "  AOI21/OAI21 is a carry chain.\n"

set i 0
foreach se $sigs {
    incr i
    if {$i > $TOP_TRACES} { break }
    set sg  [lindex $se 0]
    set rec $SIG_BEST($sg)
    set st  [lindex $rec 2]
    set ep  [lindex $rec 3]
    puts "  tracing route $i: $sg ..."

    puts $fh "\n================================================================="
    puts $fh [format "ROUTE %d: %s" $i $sg]
    puts $fh [format "  delay %.3f ns   slack %.3f   %s -> %s" \
                     [lindex $rec 1] [lindex $rec 0] $st $ep]
    puts $fh "================================================================="

    set tp [refetch_path $st $ep [lindex $rec 5]]
    if {$tp eq ""} {
        puts $fh "  (could not re-fetch this path for tracing)"
    } else {
        dump_trace $fh $tp $BLOCKS
    }

    # --- raw report_timing: hierarchical ports + net names ---
    puts $fh "\n  --- raw report_timing (hierarchical ports + net names) ---"
    set cmd [list report_timing -path_type full -delay max -nworst 1 -max_paths 1 \
                  -input_pins -nets -significant_digits 3]
    if {[sizeof_collection [get_ports -quiet $st]]} {
        lappend cmd -from [get_ports $st]
    } elseif {[sizeof_collection [get_pins -quiet $st]]} {
        lappend cmd -from [get_pins $st]
    }
    if {[sizeof_collection [get_pins -quiet $ep]]} {
        lappend cmd -to [get_pins $ep]
    } elseif {[sizeof_collection [get_ports -quiet $ep]]} {
        lappend cmd -to [get_ports $ep]
    }
    foreach b [lindex $rec 5] {
        set pp [get_pins -quiet ${b}/*]
        if {[sizeof_collection $pp]} { lappend cmd -through $pp }
    }
    if {[catch {redirect -variable rtxt {eval $cmd}}]} {
        puts $fh "  (report_timing failed for this route)"
    } else {
        puts $fh $rtxt
    }
    flush $fh
}

close $fh
puts "[file tail ${REPORT_FILE}] written"


   