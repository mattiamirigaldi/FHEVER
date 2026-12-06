#!/usr/bin/env bash
# =============================================================================
# ASIC (TSMC 65 nm LP, Synopsys Design Compiler) area/timing evaluation of
#   - X-HEEP + CVE2                      (scalar baseline, RV32VX=0)
#   - X-HEEP + ANT-V VLEN2048 / VLEN4096 (CVE2 with the integrated RVV subset,
#                                         RV32VX=1, VLEN set in the presets below)
# at several clock periods. Same configurations as scripts/fpga_eval.
# ANT-V's vector register file is mapped in the SoC SRAM (`vrf` section of
# configs/seal_embedded.hjson): the vector logic lives inside the CPU instance
# (cpu_subsystem_i), there is no separate coprocessor and X_EXT stays 0.
#
# Usage (from anywhere, ideally inside tmux):
#   scripts/asic_eval/run_asic_eval.sh                  # CVE2 VLEN2048 VLEN4096
#   scripts/asic_eval/run_asic_eval.sh CVE2 VLEN4096    # subset, in that order
#   RESULTS_DIR=synth_reports/asic_results/<run> scripts/asic_eval/run_asic_eval.sh VLEN4096  # add to a run
#   scripts/asic_eval/run_asic_eval.sh --report-only synth_reports/asic_results/<run>
#   ELAB_ONLY=1 scripts/asic_eval/run_asic_eval.sh VLEN2048   # only check that the RTL elaborates
#
# Environment overrides:
#   RESULTS_DIR     results folder (default: <repo>/synth_reports/asic_results/<timestamp>)
#   PERIODS_ANTV    clock periods in ns for the ANT-V configurations (default "15 14.5 14 13.5 13")
#   PERIODS_CVE2    clock periods in ns for CVE2                     (default "14 10")
#   MAX_JOBS        parallel DC compiles per configuration           (default 3)
#   MAX_JOBS_<CFG>  per-configuration override, e.g. MAX_JOBS_VLEN4096=1 (default MAX_JOBS)
#   DC_CORES        cores per DC compile                     (default 8)
#   DC_INIT         script that puts dc_shell-t in PATH (default /eda/scripts/init_design_vision)
#   CONDA_ENV       conda env providing fusesoc (default core-v-mini-mcu)
#   ELAB_ONLY       1 = stop after the DC elaboration of each configuration (default 0)
#
# Flow per configuration (all configurations build in this tree):
#   make clean-all -> make mcu-gen CPU=cv32e20 RV32VX=.. [VLEN=..] (checked:
#   core_v_mini_mcu_pkg.sv has the requested CpuType / RV32VX / VLEN)
#   -> make asic (FuseSoC setup)
#   -> one DC elaboration (checked: no errors, no unresolved references,
#      CVE2 modules present)
#   -> one DC compile per clock period, all starting from the same elaborated
#      design (precompiled.ddc).
# The script continues with the next configuration if one fails and
# regenerates <RESULTS_DIR>/REPORT.md, results.json and results.csv after
# every configuration.
# =============================================================================
set -uo pipefail

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(git -C "$SELF_DIR" rev-parse --show-toplevel)"
CORE_BUILD=build/openhwgroup.org_systems_core-v-mini-mcu_0
SETUP_DIR=$CORE_BUILD/asic_synthesis-design_compiler
DC_TCL=openhwgroup.org_systems_core-v-mini-mcu_0.tcl
READ_SRC=openhwgroup.org_systems_core-v-mini-mcu_0-read-sources.tcl
PKG=hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv

CONDA_ENV="${CONDA_ENV:-core-v-mini-mcu}"
DC_INIT="${DC_INIT:-/eda/scripts/init_design_vision}"
VERIBLE_BIN=/software/x-heep/verible/v0.0-3253-gf85c768c/bin
PERIODS_ANTV="${PERIODS_ANTV:-15 14.5 14 13.5 13}"
PERIODS_CVE2="${PERIODS_CVE2:-14 10}"
MAX_JOBS="${MAX_JOBS:-3}"
DC_CORES="${DC_CORES:-8}"
ELAB_ONLY="${ELAB_ONLY:-0}"
XEXT=0   # coprocessor interface unused: no coprocessor in any configuration

# ----------------------------------------------------------------------------- configurations
# Hardware parameters of each configuration, passed to `make mcu-gen` after
# COMMON_PARAMS (mcu_gen.py writes RV32VX and VLEN into core_v_mini_mcu_pkg.sv).
# Change the ANT-V vector lengths here. VLEN is in bits; the 32 vector
# registers (32 x VLEN bits) live in the 64 KiB `vrf` section of the SoC SRAM,
# so VLEN <= 16384. CVE2 passes no VLEN: it is unused with RV32VX=0.
COMMON_PARAMS="CPU=cv32e20 MEMORY_BANKS=16"
declare -A HWPARAMS=(
  [CVE2]="RV32VX=0"
  [VLEN2048]="RV32VX=1 VLEN=2048"
  [VLEN4096]="RV32VX=1 VLEN=4096"
)
ALL_CONFIGS=(CVE2 VLEN2048 VLEN4096)   # default run order

# value of KEY in the presets of configuration CFG (empty if not set)
pval() {  # pval <key> [cfg]
  local kv
  for kv in ${HWPARAMS[${2:-$CFG}]}; do [ "${kv%%=*}" = "$1" ] && { echo "${kv#*=}"; return; }; done
}

declare -A DESC=([CVE2]="Baseline: scalar CVE2 (cv32e20, RV32VX=0), no vector extension")
for c in "${ALL_CONFIGS[@]}"; do
  [ "$c" = CVE2 ] && continue
  DESC[$c]="ANT-V $c: CVE2 with integrated RVV subset (RV32VX=1), VLEN=$(pval VLEN $c), vector register file in SoC SRAM"
done
declare -A NOTE=()

# ----------------------------------------------------------------------------- helpers
ts()   { date '+%Y-%m-%d %H:%M:%S'; }
log()  { echo "[$(ts)] $*"; }
die()  { log "FATAL: $*"; exit 1; }

run() {  # run <logname> <cmd...> : run in the current dir, log it, record it
  local name=$1; shift
  CMDS+=("$*")
  log "\$ $*    (log: $OUT/logs/$name.log)"
  "$@" > "$OUT/logs/$name.log" 2>&1
  local rc=$?
  [ $rc -eq 0 ] || log "  -> exit code $rc"
  return $rc
}

write_meta() {  # write_meta <status>
  local cmds; cmds="$(printf '%s\n' "${CMDS[@]}")"
  M_NAME="$CFG" M_STATUS="$1" M_DESC="${DESC[$CFG]}" M_NOTE="${NOTE[$CFG]:-}" \
  M_PARAMS="$COMMON_PARAMS ${HWPARAMS[$CFG]}" \
  M_PERIODS="$PERIODS" M_RUNS="$(printf '%s ' "${RUN_STATUS[@]}")" \
  M_CMDS="$cmds" M_REV="$MAIN_REV" M_DIRTY="$MAIN_DIRTY" M_DIFF="$MAIN_DIFF_SHA" \
  M_START="$START" M_END="$(ts)" M_DUR="$(( ( $(date +%s) - START_S ) / 60 ))" M_TREE="$REPO" \
  M_XEXT="$XEXT" M_CORES="$DC_CORES" \
  python3 - "$OUT/meta.json" <<'EOF'
import json, os, sys
e = os.environ
params = dict(kv.split("=", 1) for kv in e["M_PARAMS"].split())
runs = dict(kv.split("=", 1) for kv in e["M_RUNS"].split())
json.dump({
    "name": e["M_NAME"], "status": e["M_STATUS"], "description": e["M_DESC"], "note": e["M_NOTE"],
    "params": params, "periods_ns": e["M_PERIODS"].split(), "run_status": runs,
    "x_ext": e["M_XEXT"], "dc_cores": e["M_CORES"],
    "commands": [c for c in e["M_CMDS"].splitlines() if c],
    "git_rev": e["M_REV"], "git_dirty": e["M_DIRTY"], "git_diff_sha256": e["M_DIFF"],
    "tree": e["M_TREE"], "start": e["M_START"], "end": e["M_END"], "duration_min": e["M_DUR"],
}, open(sys.argv[1], "w"), indent=2)
EOF
}

# the generated package must carry the requested CPU / RV32VX / VLEN
check_pkg() {
  local rv vlen; rv=$(pval RV32VX); vlen=$(pval VLEN)
  if ! grep -qE "\bCpuType = cv32e20;" $PKG || ! grep -qE "\bRV32VX = 1'b${rv};" $PKG \
     || { [ -n "$vlen" ] && ! grep -qE "\bVLEN = ${vlen};" $PKG; }; then
    log "  $PKG does not match CPU=cv32e20 RV32VX=$rv${vlen:+ VLEN=$vlen}:"
    log "    $(grep -hE '\b(CpuType|RV32VX|VLEN) =' $PKG | tr -s ' ' | tr '\n' ' ')"
    return 1
  fi
  log "  core_v_mini_mcu_pkg.sv OK: CpuType=cv32e20 RV32VX=$rv${vlen:+ VLEN=$vlen}"
}

# FuseSoC setup of the asic_synthesis target + source-list fixups
asic_setup() {
  run fusesoc_setup make asic || return 1
  [ -f "$SETUP_DIR/$READ_SRC" ] || { log "  FuseSoC setup produced no $READ_SRC"; return 1; }
  # The behavioural cve2_clock_gate (latch + AND) of the vendored CVE2 / ANT-V
  # core (<vendor dir>/rtl/cve2_clock_gate.sv) would override the TSMC65
  # integrated clock-gate cell with the same module name.
  sed -i '/\/rtl\/cve2_clock_gate\.sv/d' "$SETUP_DIR/$READ_SRC"
  grep -q "hw/asic/tsmc65/rtl/prim_tsmc65_clk.sv" "$SETUP_DIR/$READ_SRC" \
    || { log "  TSMC65 primitives missing from the source list"; return 1; }
  cp "$SETUP_DIR/$READ_SRC" "$OUT/"
}

# one DC elaboration of the configuration -> precompiled.ddc
dc_elaborate() {
  local d=$SETUP_DIR
  rm -rf "$d/work" "$d/report"; mkdir -p "$d/report"
  CMDS+=("(cd $d && ELAB_ONLY=1 X_EXT=$XEXT ARCHIVE=0 dc_shell-t -f $DC_TCL)")
  log "  DC elaboration (log: $OUT/elab/elab.log)"
  mkdir -p "$OUT/elab"
  ( cd "$d" && ELAB_ONLY=1 X_EXT=$XEXT ARCHIVE=0 DC_CORES=$DC_CORES \
      dc_shell-t -f $DC_TCL < /dev/null > "$OUT/elab/elab.log" 2>&1 )
  cp -f "$d/report/reference_elab.rpt" "$d/report/check_design_elaborate.rpt" "$OUT/elab/" 2>/dev/null
  local nerr; nerr=$(grep -c "^Error" "$OUT/elab/elab.log")
  local nunres; nunres=$(grep -c "(LINK-5)" "$OUT/elab/elab.log")
  grep -E "^Error|\(LINK-5\)" "$OUT/elab/elab.log" | sort -u | head -20 > "$OUT/elab/errors.txt"
  if [ "$nerr" -gt 0 ] || [ "$nunres" -gt 0 ] || [ ! -f "$d/report/precompiled.ddc" ]; then
    log "  elaboration FAILED: $nerr errors, $nunres unresolved references"; head -5 "$OUT/elab/errors.txt"
    return 1
  fi
  log "  elaboration OK (no errors, no unresolved references)"
}

# ANT-V presence in the elaborated design. Informative only (never fails the
# build): the ANT-V RTL is not vendored in hw/vendor yet. With RV32VX=1 the
# CPU should contain ANT-V's vector register-file interface (cve2_vrf_interface).
check_antv() {
  [ "$(pval RV32VX)" = 1 ] || return 0
  if grep -q "cve2_vrf_interface" "$OUT/elab/reference_elab.rpt" 2>/dev/null; then
    log "  verified: ANT-V vector modules elaborated (cve2_vrf_interface found)"
  else
    log "  NOTE: no cve2_vrf_interface in the elaborated design (ANT-V RTL not vendored?)"
    NOTE[$CFG]="RV32VX=1 but no ANT-V cve2_vrf_interface in the elaborated design"
  fi
}

# compile one clock period in its own copy of the setup dir (runs in background)
dc_compile() {  # dc_compile <period>
  local T=$1 rd="$CORE_BUILD/asic_T$1" od="$OUT/T$1"
  rm -rf "$rd" "$od"; mkdir -p "$rd" "$od"
  ( cd "$SETUP_DIR" && cp -a Makefile *.tcl generated "$REPO/$rd/" 2>/dev/null )
  mkdir -p "$rd/report"
  echo "(cd $rd && CLK_PERIOD=$T X_EXT=$XEXT PRECOMPILED_DDC=<elab>/precompiled.ddc PATH_PROFILE=0 ARCHIVE=0 DC_CORES=$DC_CORES make)" > "$od/command.txt"
  ( cd "$rd" && CLK_PERIOD=$T X_EXT=$XEXT PRECOMPILED_DDC="$REPO/$SETUP_DIR/report/precompiled.ddc" \
      PATH_PROFILE=0 ARCHIVE=0 DC_CORES=$DC_CORES \
      /usr/bin/time -v make < /dev/null > "$od/make.log" 2>&1 )
  # keep reports and metrics, not the (large) ddc / netlist
  cp -f "$rd"/report/*.rpt "$rd"/report/synth.log "$rd"/report/metrics_dc.txt "$od/" 2>/dev/null
  rm -f "$od/constraint.rpt" "$od/disabled_arcs.rpt" "$od/check_timing_elaborate.rpt"  # 10-40 MB each
  if grep -q "=== synthesis done" "$od/synth.log" 2>/dev/null; then echo OK > "$od/status"
  else echo FAILED > "$od/status"; fi
  rm -rf "$rd/work"
}

run_periods() {  # compile all periods with at most $1 parallel jobs
  local jobs=$1 T
  [ "$ELAB_ONLY" = 1 ] && { log "  ELAB_ONLY=1: skipping compiles"; return 0; }
  CMDS+=("for T in $PERIODS: (cd $CORE_BUILD/asic_T\$T && CLK_PERIOD=\$T X_EXT=$XEXT PRECOMPILED_DDC=.../precompiled.ddc PATH_PROFILE=0 ARCHIVE=0 make)")
  for T in $PERIODS; do
    while [ "$(jobs -rp | wc -l)" -ge "$jobs" ]; do sleep 30; done
    log "  DC compile CLK_PERIOD=$T ns started"
    dc_compile "$T" &
    sleep 5
  done
  wait
  local all_ok=0
  for T in $PERIODS; do
    local st; st=$(cat "$OUT/T$T/status" 2>/dev/null || echo FAILED)
    RUN_STATUS+=("T$T=$st")
    log "  CLK_PERIOD=$T ns: $st  (WNS $(grep -m1 '^setup.SYSTEM_CLK.slack=' "$OUT/T$T/metrics_dc.txt" 2>/dev/null | cut -d= -f2) ns)"
    [ "$st" = OK ] || all_ok=1
  done
  return $all_ok
}

# ----------------------------------------------------------------------------- build
build_config() {
  PERIODS=$PERIODS_ANTV; [ "$CFG" = CVE2 ] && PERIODS=$PERIODS_CVE2
  cd "$REPO" || return 1
  # shellcheck disable=SC2206
  local P=($COMMON_PARAMS ${HWPARAMS[$CFG]})
  run clean   make clean-all || return 1
  [ -d build ] && { log "  build/ still exists after clean-all"; return 1; }
  run mcu_gen make mcu-gen "${P[@]}" || return 1
  check_pkg || return 1
  cp $PKG hw/core-v-mini-mcu/core_v_mini_mcu.sv hw/core-v-mini-mcu/cpu_subsystem.sv "$OUT/"
  asic_setup || return 1
  dc_elaborate || return 1
  grep -qE "cve2_" "$OUT/elab/reference_elab.rpt" || { log "  no cve2_ modules in the elaborated design"; return 1; }
  log "  verified: CVE2 elaborated"
  check_antv
  local jobs_var="MAX_JOBS_$CFG"
  run_periods "${!jobs_var:-$MAX_JOBS}"
}

make_report() {
  python3 "$SELF_DIR/make_report.py" "$RESULTS_DIR" || log "report generation failed"
}

# ----------------------------------------------------------------------------- main
if [ "${1:-}" = "--report-only" ]; then
  RESULTS_DIR="$(cd "${2:?results dir}" && pwd)"; make_report; exit 0
fi

CONFIGS=("$@"); [ ${#CONFIGS[@]} -eq 0 ] && CONFIGS=("${ALL_CONFIGS[@]}")
for c in "${CONFIGS[@]}"; do
  [ -n "${HWPARAMS[$c]+x}" ] || die "unknown configuration '$c' (${ALL_CONFIGS[*]})"
done

RESULTS_DIR="${RESULTS_DIR:-$REPO/synth_reports/asic_results/$(date +%Y%m%d_%H%M%S)}"
mkdir -p "$RESULTS_DIR"; RESULTS_DIR="$(cd "$RESULTS_DIR" && pwd)"
exec > >(tee -a "$RESULTS_DIR/run.log") 2>&1

# --- tools
if ! command -v dc_shell-t >/dev/null 2>&1; then
  # shellcheck disable=SC1090
  source "$DC_INIT" > /dev/null || die "cannot source $DC_INIT"
fi
if ! command -v fusesoc >/dev/null 2>&1; then
  set +u
  for c in "$HOME/miniconda3/etc/profile.d/conda.sh" /software/miniconda3/etc/profile.d/conda.sh; do
    [ -f "$c" ] && { source "$c"; break; }
  done
  conda activate "$CONDA_ENV" || die "cannot activate conda env $CONDA_ENV"
  set -u
fi
# conda python must come before pyenv shims (the Makefile uses `which python`)
[ -n "${CONDA_PREFIX:-}" ] && export PATH="$CONDA_PREFIX/bin:$PATH"
command -v verible-verilog-format >/dev/null 2>&1 || export PATH="$VERIBLE_BIN:$PATH"
command -v fusesoc >/dev/null || die "fusesoc not found"
command -v dc_shell-t >/dev/null || die "dc_shell-t not found"
python -c "import hjson, mako" 2>/dev/null || die "python ($(command -v python)) lacks hjson/mako"
DC_VERSION=$(dc_shell-t -version 2>/dev/null | grep -m1 -oE "[A-Z]-[0-9]{4}\.[0-9]{2}[-A-Z0-9]*" || echo unknown)
log "fusesoc: $(command -v fusesoc)   python: $(command -v python)   dc_shell-t: $(command -v dc_shell-t) ($DC_VERSION)"
log "results: $RESULTS_DIR"
log "configurations: ${CONFIGS[*]}   periods ANT-V: $PERIODS_ANTV   CVE2: $PERIODS_CVE2"
for c in "${CONFIGS[@]}"; do log "  $c: make mcu-gen $COMMON_PARAMS ${HWPARAMS[$c]}"; done
log "parallel compiles: $MAX_JOBS, $DC_CORES cores each   ELAB_ONLY=$ELAB_ONLY"
echo "$DC_VERSION" > "$RESULTS_DIR/dc_version.txt"

# --- snapshot of the tree (uncommitted changes are saved as a patch)
cd "$REPO"
MAIN_REV=$(git rev-parse --short HEAD)
MAIN_DIRTY=$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo 1 || echo 0)
git diff HEAD > "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch"
MAIN_DIFF_SHA=$(sha256sum < "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch" | cut -c1-64)
mkdir -p "$RESULTS_DIR/dc_flow"
cp scripts/synthesis/dc_shell/*.tcl "$RESULTS_DIR/dc_flow/"

# --- keep the reports of whatever was synthesized before (clean-all deletes them)
if [ -f "$REPO/$SETUP_DIR/report/qor.rpt" ] && [ ! -d "$RESULTS_DIR/_previous_build" ]; then
  mkdir -p "$RESULTS_DIR/_previous_build"
  cp "$REPO/$SETUP_DIR"/report/{qor,area,power,clocks,timing_index200}.rpt "$RESULTS_DIR/_previous_build/" 2>/dev/null
  log "archived reports of the previous ASIC build in _previous_build/"
fi

declare -A RESULT
for CFG in "${CONFIGS[@]}"; do
  OUT="$RESULTS_DIR/$CFG"; rm -rf "$OUT"; mkdir -p "$OUT/logs"
  CMDS=(); RUN_STATUS=(); START=$(ts); START_S=$(date +%s); PERIODS=""
  log "==================== $CFG: ${DESC[$CFG]}"
  build_config
  rc=$?
  if [ $rc -eq 0 ]; then RESULT[$CFG]=OK
  elif [ ${#RUN_STATUS[@]} -gt 0 ] && printf '%s\n' "${RUN_STATUS[@]}" | grep -q "=OK"; then RESULT[$CFG]=PARTIAL
  else RESULT[$CFG]=FAILED; fi
  [ "$ELAB_ONLY" = 1 ] && [ $rc -eq 0 ] && RESULT[$CFG]=ELAB_OK
  write_meta "${RESULT[$CFG]}"
  log "==================== $CFG: ${RESULT[$CFG]} ($(( ( $(date +%s) - START_S ) / 60 )) min)"
  cd "$REPO"; make_report
done

log "SUMMARY"
for CFG in "${CONFIGS[@]}"; do log "  $CFG: ${RESULT[$CFG]}"; done
log "report: $RESULTS_DIR/REPORT.md"
