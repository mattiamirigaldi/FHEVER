#!/usr/bin/env bash
# =============================================================================
# FPGA (ZCU104) area/timing evaluation of X-HEEP + CVE2 (scalar baseline,
# RV32VX=0) and of X-HEEP + ANT-V VLEN2048/VLEN4096 (CVE2 with the integrated
# RVV subset, RV32VX=1, VLEN set in the presets below). ANT-V's vector
# register file is mapped in the SoC SRAM: the vector logic lives inside the
# CPU instance (cpu_subsystem_i), there is no separate coprocessor, X_EXT=0.
#
# Usage (from anywhere, ideally inside tmux):
#   scripts/fpga_eval/run_fpga_eval.sh                 # CVE2 VLEN2048 VLEN4096
#   scripts/fpga_eval/run_fpga_eval.sh VLEN4096 CVE2   # subset, in that order
#   RESULTS_DIR=fpga_results/<run> scripts/fpga_eval/run_fpga_eval.sh CVE2   # add to an existing run
#   scripts/fpga_eval/run_fpga_eval.sh --report-only fpga_results/<run>
#
# Environment overrides:
#   RESULTS_DIR      results folder (default: <repo>/fpga_results/<timestamp>)
#   CONDA_ENV        conda env providing fusesoc (default: core-v-mini-mcu)
#   VIVADO_SETTINGS  Vivado settings64.sh (default: /eda/xilinx/2022.2/...)
#   KEEP_DCP=0       do not archive the routed checkpoint (34 MB+ each)
#
# Each configuration is built from a clean tree (make clean-all), all in this
# tree. The script continues with the next configuration if one fails, and
# regenerates <RESULTS_DIR>/REPORT.md after every configuration.
# =============================================================================
set -uo pipefail

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(git -C "$SELF_DIR" rev-parse --show-toplevel)"
BOARD=zcu104
CORE_DIR=build/openhwgroup.org_systems_core-v-mini-mcu_0/${BOARD}-vivado
RUNS_DIR=$CORE_DIR/openhwgroup.org_systems_core-v-mini-mcu_0.runs
DCP_REL=$RUNS_DIR/impl_1/xilinx_core_v_mini_mcu_wrapper_routed.dcp
BIT_REL=$CORE_DIR/openhwgroup.org_systems_core-v-mini-mcu_0.bit
PKG=hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv

CONDA_ENV="${CONDA_ENV:-core-v-mini-mcu}"
VIVADO_SETTINGS="${VIVADO_SETTINGS:-/eda/xilinx/2022.2/Vivado/2022.2/settings64.sh}"
KEEP_DCP="${KEEP_DCP:-1}"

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

# run <logname> <cmd...> : run a command in the current dir, log it, record it
run() {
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
  M_CMDS="$cmds" M_REV="$MAIN_REV" M_DIRTY="$MAIN_DIRTY" M_DIFF="$MAIN_DIFF_SHA" \
  M_START="$START" M_END="$(ts)" M_DUR="$(( ( $(date +%s) - START_S ) / 60 ))" M_TREE="$REPO" \
  python3 - "$OUT/meta.json" <<'EOF'
import json, os, sys
e = os.environ
params = dict(kv.split("=", 1) for kv in e["M_PARAMS"].split())
json.dump({
    "name": e["M_NAME"], "status": e["M_STATUS"], "description": e["M_DESC"], "note": e["M_NOTE"],
    "params": params, "commands": [c for c in e["M_CMDS"].splitlines() if c],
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

# ANT-V presence in the synthesized design. Informative only (never fails the
# build): the ANT-V RTL is not vendored in hw/vendor yet. With RV32VX=1 the
# CPU should contain ANT-V's vector register-file interface (cve2_vrf_interface).
check_antv() {
  [ "$(pval RV32VX)" = 1 ] || return 0
  local n; n=$(python3 -c "import json;print(json.load(open('$OUT/metrics/metrics.json')).get('n_antv_instances', 0))" 2>/dev/null)
  if grep -q "synthesizing module 'cve2_vrf_interface" "$OUT/logs/synth_runme.log" 2>/dev/null; then
    log "  verified: ANT-V vector modules synthesized (cve2_vrf_interface; ${n:-?} ANT-V module instances in the routed netlist)"
  else
    log "  NOTE: cve2_vrf_interface not synthesized (ANT-V RTL not vendored?)"
    NOTE[$CFG]="RV32VX=1 but no ANT-V cve2_vrf_interface in the synthesis log"
  fi
}

collect() {  # collect results of a finished (or failed) vivado build in $REPO
  mkdir -p "$OUT/logs" "$OUT/vivado_reports" "$OUT/metrics"
  cp -f "$REPO/buildvivado.log" "$OUT/logs/" 2>/dev/null
  cp -f "$REPO/$RUNS_DIR/synth_1/runme.log" "$OUT/logs/synth_runme.log" 2>/dev/null
  cp -f "$REPO/$RUNS_DIR/impl_1/runme.log"  "$OUT/logs/impl_runme.log"  2>/dev/null
  cp -f "$REPO"/$RUNS_DIR/impl_1/*.rpt "$REPO"/$RUNS_DIR/synth_1/*.rpt "$OUT/vivado_reports/" 2>/dev/null
  grep -h "^ERROR" "$OUT"/logs/*runme.log "$OUT/logs/buildvivado.log" 2>/dev/null | sort -u | head -50 > "$OUT/logs/errors.txt"

  local dcp="$REPO/$DCP_REL"
  if [ ! -f "$dcp" ] || [ "$dcp" -ot "$OUT/.start" ]; then
    log "  no fresh routed checkpoint -> implementation FAILED (first errors below)"
    head -5 "$OUT/logs/errors.txt"
    # If synthesis completed, keep post-synthesis utilization (e.g. design does not fit)
    local sdcp="$REPO/$RUNS_DIR/synth_1/xilinx_core_v_mini_mcu_wrapper.dcp"
    if [ -f "$sdcp" ] && [ ! "$sdcp" -ot "$OUT/.start" ]; then
      log "  synthesis checkpoint present -> extracting post-synthesis utilization"
      vivado -mode batch -nojournal -nolog -source "$SELF_DIR/extract_metrics.tcl" \
             -tclargs "$sdcp" "$OUT/metrics" synth > "$OUT/logs/extract_metrics_synth.log" 2>&1
      grep -q METRICS_DONE "$OUT/logs/extract_metrics_synth.log" && return 2
    fi
    return 1
  fi
  [ "$KEEP_DCP" = 1 ] && cp -f "$dcp" "$OUT/"
  if [ -f "$REPO/$BIT_REL" ] && [ ! "$REPO/$BIT_REL" -ot "$OUT/.start" ]; then
    cp -f "$REPO/$BIT_REL" "$OUT/"
  else
    log "  WARNING: no fresh bitstream (metrics still extracted from routed dcp)"
  fi

  log "  extracting metrics from routed checkpoint"
  vivado -mode batch -nojournal -nolog -source "$SELF_DIR/extract_metrics.tcl" \
         -tclargs "$dcp" "$OUT/metrics" > "$OUT/logs/extract_metrics.log" 2>&1
  if ! grep -q METRICS_DONE "$OUT/logs/extract_metrics.log"; then
    log "  metric extraction FAILED (see logs/extract_metrics.log)"; return 1
  fi
  if grep -qE "nets with routing errors[ .]*: *[1-9]" "$OUT/vivado_reports/"*route_status*.rpt 2>/dev/null; then
    log "  WARNING: design has nets with routing errors"
  fi
  return 0
}

# ----------------------------------------------------------------------------- build
build_config() {
  cd "$REPO" || return 1
  # shellcheck disable=SC2206
  local P=($COMMON_PARAMS ${HWPARAMS[$CFG]})
  run clean   make clean-all || return 1
  [ -d build ] && { log "  build/ still exists after clean-all"; return 1; }
  run mcu_gen make mcu-gen "${P[@]}" || return 1
  check_pkg || return 1
  cp $PKG hw/core-v-mini-mcu/core_v_mini_mcu.sv hw/core-v-mini-mcu/cpu_subsystem.sv "$OUT/"
  local sha_before; sha_before=$(sha256sum $PKG)
  run vivado  make vivado-fpga FPGA_BOARD=$BOARD
  [ "$(sha256sum $PKG)" = "$sha_before" ] || { log "  core_v_mini_mcu_pkg.sv changed during the build!"; return 1; }
  collect; local crc=$?; [ $crc -eq 0 ] || return $crc
  # cross-check with what Vivado synthesized
  grep -q "synthesizing module 'cve2_top" "$OUT/logs/synth_runme.log" \
    || { log "  cve2_top not found in synthesis log"; return 1; }
  log "  verified: CVE2 synthesized"
  check_antv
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

RESULTS_DIR="${RESULTS_DIR:-$REPO/fpga_results/$(date +%Y%m%d_%H%M%S)}"
mkdir -p "$RESULTS_DIR"; RESULTS_DIR="$(cd "$RESULTS_DIR" && pwd)"
exec > >(tee -a "$RESULTS_DIR/run.log") 2>&1

# --- tools
if ! command -v vivado >/dev/null 2>&1; then
  # shellcheck disable=SC1090
  source "$VIVADO_SETTINGS" || die "cannot source $VIVADO_SETTINGS"
fi
if ! command -v fusesoc >/dev/null 2>&1; then
  set +u
  for c in "$HOME/miniconda3/etc/profile.d/conda.sh" /software/miniconda3/etc/profile.d/conda.sh; do
    [ -f "$c" ] && { source "$c"; break; }
  done
  conda activate "$CONDA_ENV" || die "cannot activate conda env $CONDA_ENV"
  set -u
fi
command -v fusesoc >/dev/null || die "fusesoc not found"
command -v vivado  >/dev/null || die "vivado not found"
log "fusesoc: $(command -v fusesoc)   vivado: $(command -v vivado) ($(vivado -version 2>/dev/null | head -1))"
log "results: $RESULTS_DIR"
log "configurations: ${CONFIGS[*]}"
for c in "${CONFIGS[@]}"; do log "  $c: make mcu-gen $COMMON_PARAMS ${HWPARAMS[$c]}"; done

# --- snapshot of the tree (uncommitted changes are saved as a patch)
cd "$REPO"
MAIN_REV=$(git rev-parse --short HEAD)
MAIN_DIRTY=$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo 1 || echo 0)
git diff HEAD > "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch"
MAIN_DIFF_SHA=$(sha256sum < "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch" | cut -c1-64)

# --- keep the reports of whatever was built before (clean-all deletes them)
if [ -f "$REPO/$DCP_REL" ] && [ ! -d "$RESULTS_DIR/_previous_build" ]; then
  mkdir -p "$RESULTS_DIR/_previous_build"
  cp "$REPO"/$RUNS_DIR/impl_1/*.rpt "$REPO/$PKG" "$RESULTS_DIR/_previous_build/" 2>/dev/null
  log "archived reports of the previous build in _previous_build/"
fi

declare -A RESULT
for CFG in "${CONFIGS[@]}"; do
  OUT="$RESULTS_DIR/$CFG"; rm -rf "$OUT"; mkdir -p "$OUT/logs"; touch "$OUT/.start"
  CMDS=(); START=$(ts); START_S=$(date +%s)
  log "==================== $CFG: ${DESC[$CFG]}"
  build_config
  rc=$?
  case $rc in
    0) RESULT[$CFG]=OK ;;
    2) RESULT[$CFG]=SYNTH_ONLY ;;   # synthesized, but placement/routing failed
    *) RESULT[$CFG]=FAILED ;;
  esac
  write_meta "${RESULT[$CFG]}"
  log "==================== $CFG: ${RESULT[$CFG]} ($(( ( $(date +%s) - START_S ) / 60 )) min)"
  cd "$REPO"; make_report
done

log "SUMMARY"
for CFG in "${CONFIGS[@]}"; do log "  $CFG: ${RESULT[$CFG]}"; done
log "report: $RESULTS_DIR/REPORT.md"
