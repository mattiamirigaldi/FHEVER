#!/usr/bin/env bash
# =============================================================================
# FPGA (ZCU104) area/timing evaluation of X-HEEP + Vicuna (LOW/MEDIUM/HIGH)
# and of the X-HEEP + CVE2-V baseline (no Vicuna).
#
# Usage (from anywhere, ideally inside tmux):
#   scripts/fpga_eval/run_fpga_eval.sh                 # LOW MEDIUM CVE2V HIGH
#   scripts/fpga_eval/run_fpga_eval.sh LOW HIGH        # subset, in that order
#   RESULTS_DIR=fpga_results/<run> scripts/fpga_eval/run_fpga_eval.sh CVE2V   # add to an existing run
#   scripts/fpga_eval/run_fpga_eval.sh --report-only fpga_results/<run>
#
# Environment overrides:
#   RESULTS_DIR      results folder (default: <repo>/fpga_results/<timestamp>)
#   CONDA_ENV        conda env providing fusesoc (default: core-v-mini-mcu)
#   VIVADO_SETTINGS  Vivado settings64.sh (default: /eda/xilinx/2022.2/...)
#   CVE2V_WT         git worktree used for the CVE2-V build
#                    (default: <repo>/../x-heep-seal-embedded-cve2v)
#   KEEP_DCP=0       do not archive the routed checkpoint (34 MB+ each)
#
# Each configuration is built from a clean tree (make clean-all). The script
# continues with the next configuration if one fails, and regenerates
# <RESULTS_DIR>/REPORT.md after every configuration.
# =============================================================================
set -uo pipefail

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(git -C "$SELF_DIR" rev-parse --show-toplevel)"
BOARD=zcu104
CORE_DIR=build/openhwgroup.org_systems_core-v-mini-mcu_0/${BOARD}-vivado
RUNS_DIR=$CORE_DIR/openhwgroup.org_systems_core-v-mini-mcu_0.runs
DCP_REL=$RUNS_DIR/impl_1/xilinx_core_v_mini_mcu_wrapper_routed.dcp
BIT_REL=$CORE_DIR/openhwgroup.org_systems_core-v-mini-mcu_0.bit

CVE2V_REV=25e43694d4731ad4991cffcb75469fde2a347d70   # tip of tmp-vectorized-seal (= 737bf9b^)
CVE2V_WT="${CVE2V_WT:-$(dirname "$REPO")/x-heep-seal-embedded-cve2v}"
CVE2V_VLEN=2048
CONDA_ENV="${CONDA_ENV:-core-v-mini-mcu}"
VIVADO_SETTINGS="${VIVADO_SETTINGS:-/eda/xilinx/2022.2/Vivado/2022.2/settings64.sh}"
KEEP_DCP="${KEEP_DCP:-1}"

# ----------------------------------------------------------------------------- configurations
# Vicuna parameters (passed to BOTH `make config-vicuna` and `make mcu-gen`,
# because mcu-gen depends on config-vicuna and would otherwise regenerate
# vproc_config.sv with the Makefile defaults).
# HIGH: VMEM_W=32 instead of 512 (XIF_MEM_W is fixed to 32 -> $fatal otherwise).
declare -A VPARAMS=(
  [LOW]="VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some TARGET_TECH=fpga"
  [MEDIUM]="VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=fpga"
  [HIGH]="VPROC_CONFIG=triple VREG_W=2048 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=fpga"
)
declare -A EXP_PIPES=([LOW]=1 [MEDIUM]=2 [HIGH]=3)
declare -A DESC=(
  [LOW]="Vicuna LOW: compact preset (1 pipeline, 32-bit), VLEN=128, CV32E40X host with X-IF"
  [MEDIUM]="Vicuna MEDIUM: dual preset (2 pipelines), VLEN=512, VPORT_POLICY=few, CV32E40X host with X-IF"
  [HIGH]="Vicuna HIGH: triple preset (3 pipelines), VLEN=2048, VPORT_POLICY=some (1024-bit ALU and MUL pipelines), VMEM_W=32, CV32E40X host with X-IF"
  [CVE2V]="Baseline: CVE2 with vector extension (cve2_xif_wrapper, RV32VX=1, VLEN=${CVE2V_VLEN}), no Vicuna"
)
declare -A NOTE=(
  [HIGH]="VMEM_W=32: the X-IF memory interface (XIF_MEM_W) is fixed to 32 bits"
  [CVE2V]="commit ${CVE2V_REV:0:7} (tmp-vectorized-seal)"
)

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
  M_PARAMS="${VPARAMS[$CFG]:-CPU=cv32e20 MEMORY_BANKS=16 VLEN=$CVE2V_VLEN RV32VX=1}" \
  M_CMDS="$cmds" M_REV="$GIT_REV" M_DIRTY="$GIT_DIRTY" M_DIFF="$GIT_DIFF_SHA" \
  M_START="$START" M_END="$(ts)" M_DUR="$(( ( $(date +%s) - START_S ) / 60 ))" M_TREE="$TREE" \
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

# Value of "parameter ... NAME = value;" in vproc_config.sv
vcfg_get() { grep -E "parameter .*\b$1\b[^=]*=" "$2" | head -1 | sed -E 's/^[^=]*= *([^;]*);.*/\1/'; }

check_vproc_config() {  # check_vproc_config <file>
  local f=$1 vreg pipes
  local want_vreg; want_vreg=$(sed -E 's/.*VREG_W=([0-9]+).*/\1/' <<<"${VPARAMS[$CFG]}")
  vreg=$(vcfg_get VREG_W "$f"); pipes=$(vcfg_get PIPE_CNT "$f")
  if [ "$vreg" != "$want_vreg" ] || [ "$pipes" != "${EXP_PIPES[$CFG]}" ]; then
    log "  vproc_config.sv mismatch: VREG_W=$vreg (want $want_vreg), PIPE_CNT=$pipes (want ${EXP_PIPES[$CFG]})"
    return 1
  fi
  log "  vproc_config.sv OK: VREG_W=$vreg PIPE_CNT=$pipes PIPE_W=$(vcfg_get PIPE_W "$f")"
}

# Decode the first "Parameter VREG_W bound to: 32'b..." of the synthesis log
synth_vreg_w() {
  local b; b=$(grep -m1 "Parameter VREG_W bound to" "$1" | sed -E "s/.*'b([01]+).*/\1/")
  [ -n "$b" ] && echo $((2#$b))
}

collect() {  # collect results of a finished (or failed) vivado build in $TREE
  mkdir -p "$OUT/logs" "$OUT/vivado_reports" "$OUT/metrics"
  cp -f "$TREE/buildvivado.log" "$OUT/logs/" 2>/dev/null
  cp -f "$TREE/$RUNS_DIR/synth_1/runme.log" "$OUT/logs/synth_runme.log" 2>/dev/null
  cp -f "$TREE/$RUNS_DIR/impl_1/runme.log"  "$OUT/logs/impl_runme.log"  2>/dev/null
  cp -f "$TREE"/$RUNS_DIR/impl_1/*.rpt "$TREE"/$RUNS_DIR/synth_1/*.rpt "$OUT/vivado_reports/" 2>/dev/null
  grep -h "^ERROR" "$OUT"/logs/*runme.log "$OUT/logs/buildvivado.log" 2>/dev/null | sort -u | head -50 > "$OUT/logs/errors.txt"

  local dcp="$TREE/$DCP_REL"
  if [ ! -f "$dcp" ] || [ "$dcp" -ot "$OUT/.start" ]; then
    log "  no fresh routed checkpoint -> implementation FAILED (first errors below)"
    head -5 "$OUT/logs/errors.txt"
    # If synthesis completed, keep post-synthesis utilization (e.g. design does not fit)
    local sdcp="$TREE/$RUNS_DIR/synth_1/xilinx_core_v_mini_mcu_wrapper.dcp"
    if [ -f "$sdcp" ] && [ ! "$sdcp" -ot "$OUT/.start" ]; then
      log "  synthesis checkpoint present -> extracting post-synthesis utilization"
      vivado -mode batch -nojournal -nolog -source "$SELF_DIR/extract_metrics.tcl" \
             -tclargs "$sdcp" "$OUT/metrics" synth > "$OUT/logs/extract_metrics_synth.log" 2>&1
      grep -q METRICS_DONE "$OUT/logs/extract_metrics_synth.log" && return 2
    fi
    return 1
  fi
  [ "$KEEP_DCP" = 1 ] && cp -f "$dcp" "$OUT/"
  if [ -f "$TREE/$BIT_REL" ] && [ ! "$TREE/$BIT_REL" -ot "$OUT/.start" ]; then
    cp -f "$TREE/$BIT_REL" "$OUT/"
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

# ----------------------------------------------------------------------------- builds
build_vicuna() {
  TREE=$REPO; cd "$REPO" || return 1
  # shellcheck disable=SC2206
  local P=(${VPARAMS[$CFG]})
  run clean        make clean-all || return 1
  [ -d build ] && { log "  build/ still exists after clean-all"; return 1; }
  run config_vicuna make config-vicuna "${P[@]}" || return 1
  check_vproc_config hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv || return 1
  run mcu_gen      make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 "${P[@]}" || return 1
  check_vproc_config hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv || return 1
  grep -q "CpuType = cv32e40x" hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv || { log "  CpuType != cv32e40x"; return 1; }
  cp hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv \
     hw/core-v-mini-mcu/core_v_mini_mcu.sv "$OUT/"
  local sha_before; sha_before=$(sha256sum hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv)
  run vivado       make vivado-fpga FPGA_BOARD=$BOARD "FUSESOC_PARAM=--X_EXT=1"
  [ "$(sha256sum hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv)" = "$sha_before" ] \
    || { log "  vproc_config.sv changed during the build!"; return 1; }
  collect; local crc=$?; [ $crc -eq 0 ] || return $crc
  # cross-check with what Vivado elaborated
  local want; want=$(sed -E 's/.*VREG_W=([0-9]+).*/\1/' <<<"${VPARAMS[$CFG]}")
  local got;  got=$(synth_vreg_w "$OUT/logs/synth_runme.log")
  [ "$got" = "$want" ] || { log "  synthesized VREG_W=$got != $want"; return 1; }
  local nv; nv=$(python3 -c "import json;print(json.load(open('$OUT/metrics/metrics.json'))['n_vicuna_primitives'])")
  [ "$nv" -gt 0 ] || { log "  no Vicuna cells in routed netlist"; return 1; }
  log "  verified: synthesized VREG_W=$got, $nv Vicuna primitives in routed netlist"
}

build_cve2v() {
  if [ ! -d "$CVE2V_WT" ]; then
    log "creating git worktree $CVE2V_WT at ${CVE2V_REV:0:7}"
    git -C "$REPO" worktree add --detach "$CVE2V_WT" "$CVE2V_REV" || return 1
  fi
  TREE=$CVE2V_WT; cd "$CVE2V_WT" || return 1
  [ "$(git rev-parse HEAD)" = "$CVE2V_REV" ] || { log "  worktree is not at $CVE2V_REV"; return 1; }
  GIT_REV=$(git rev-parse --short HEAD)
  run clean   make clean-all || return 1
  [ -d build ] && { log "  build/ still exists after clean-all"; return 1; }
  run mcu_gen make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 VLEN=$CVE2V_VLEN RV32VX=1 || return 1
  # git state of the RTL that is actually built (after mcu-gen regenerated the sources)
  GIT_DIRTY=$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo 1 || echo 0)
  GIT_DIFF_SHA=$(git diff HEAD | sha256sum | cut -c1-64)
  log "  worktree after mcu-gen: $([ "$GIT_DIRTY" = 0 ] && echo "identical to ${CVE2V_REV:0:7}" || echo "differs from ${CVE2V_REV:0:7}")"
  local pkg=hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv
  grep -q "CpuType = cv32e20;" $pkg && grep -q "VLEN = $CVE2V_VLEN;" $pkg && grep -q "RV32VX = 1'b1" $pkg \
    || { log "  generated core_v_mini_mcu_pkg.sv does not match CPU=cv32e20 VLEN=$CVE2V_VLEN RV32VX=1"; return 1; }
  if grep -rq "vproc_core" hw/core-v-mini-mcu/*.sv hw/system/*.sv; then log "  unexpected Vicuna reference"; return 1; fi
  cp $pkg hw/core-v-mini-mcu/core_v_mini_mcu.sv hw/core-v-mini-mcu/cpu_subsystem.sv "$OUT/"
  run vivado  make vivado-fpga FPGA_BOARD=$BOARD
  collect; local crc=$?; [ $crc -eq 0 ] || return $crc
  local nv; nv=$(python3 -c "import json;print(json.load(open('$OUT/metrics/metrics.json'))['n_vicuna_primitives'])")
  [ "$nv" -eq 0 ] || { log "  Vicuna cells found in CVE2-V netlist"; return 1; }
  grep -q "cve2_xif_wrapper\|cve2_vrf_interface" "$OUT/logs/synth_runme.log" \
    || { log "  vector CVE2 modules not found in synthesis log"; return 1; }
  log "  verified: vector CVE2 synthesized, no Vicuna cells"
}

make_report() {
  python3 "$SELF_DIR/make_report.py" "$RESULTS_DIR" || log "report generation failed"
}

# ----------------------------------------------------------------------------- main
if [ "${1:-}" = "--report-only" ]; then
  RESULTS_DIR="$(cd "${2:?results dir}" && pwd)"; make_report; exit 0
fi

CONFIGS=("$@"); [ ${#CONFIGS[@]} -eq 0 ] && CONFIGS=(LOW MEDIUM CVE2V HIGH)
for c in "${CONFIGS[@]}"; do
  [[ "$c" =~ ^(LOW|MEDIUM|HIGH|CVE2V)$ ]] || die "unknown configuration '$c' (LOW|MEDIUM|HIGH|CVE2V)"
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

# --- snapshot of the main tree (the Vicuna integration is uncommitted)
cd "$REPO"
MAIN_REV=$(git rev-parse --short HEAD)
MAIN_DIRTY=$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo 1 || echo 0)
git diff HEAD > "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch"
MAIN_DIFF_SHA=$(sha256sum < "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch" | cut -c1-64)
ORIG_VCFG="$RESULTS_DIR/.orig_vproc_config.sv"
cp hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv "$ORIG_VCFG"
trap 'cp -f "$ORIG_VCFG" "$REPO/hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv" && echo "[$(ts)] restored original vproc_config.sv"' EXIT

# --- keep the reports of whatever was built before (clean-all deletes them)
if [ -f "$REPO/$DCP_REL" ] && [ ! -d "$RESULTS_DIR/_previous_build" ]; then
  mkdir -p "$RESULTS_DIR/_previous_build"
  cp "$REPO"/$RUNS_DIR/impl_1/*.rpt "$REPO/hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv" "$RESULTS_DIR/_previous_build/" 2>/dev/null
  log "archived reports of the previous build in _previous_build/"
fi

declare -A RESULT
for CFG in "${CONFIGS[@]}"; do
  OUT="$RESULTS_DIR/$CFG"; rm -rf "$OUT"; mkdir -p "$OUT/logs"; touch "$OUT/.start"
  CMDS=(); START=$(ts); START_S=$(date +%s)
  GIT_REV=$MAIN_REV; GIT_DIRTY=$MAIN_DIRTY; GIT_DIFF_SHA=$MAIN_DIFF_SHA
  log "==================== $CFG: ${DESC[$CFG]}"
  if [ "$CFG" = CVE2V ]; then build_cve2v; else build_vicuna; fi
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
