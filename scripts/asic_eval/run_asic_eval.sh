#!/usr/bin/env bash
# =============================================================================
# ASIC (TSMC 65 nm LP, Synopsys Design Compiler) area/timing evaluation of
#   - X-HEEP + Vicuna LOW / MEDIUM / HIGH  (CV32E40X host, X-IF)
#   - X-HEEP + CVE2-V baseline (CVE2 with vector extension, no Vicuna)
# at several clock periods. Same configurations as scripts/fpga_eval.
#
# Usage (from anywhere, ideally inside tmux):
#   scripts/asic_eval/run_asic_eval.sh                  # LOW MEDIUM CVE2V HIGH
#   scripts/asic_eval/run_asic_eval.sh LOW CVE2V        # subset, in that order
#   RESULTS_DIR=synth_reports/asic_results/<run> scripts/asic_eval/run_asic_eval.sh HIGH  # add to a run
#   scripts/asic_eval/run_asic_eval.sh --report-only synth_reports/asic_results/<run>
#   ELAB_ONLY=1 scripts/asic_eval/run_asic_eval.sh CVE2V   # only check that the RTL elaborates
#
# Environment overrides:
#   RESULTS_DIR     results folder (default: <repo>/synth_reports/asic_results/<timestamp>)
#   PERIODS_VICUNA  clock periods in ns for LOW/MEDIUM/HIGH (default "15 14.5 14 13.5 13")
#   PERIODS_CVE2V   clock periods in ns for CVE2V            (default "14 10")
#   MAX_JOBS        parallel DC compiles per configuration     (default 3)
#   MAX_JOBS_HIGH   parallel DC compiles for HIGH              (default 1, memory)
#   DC_CORES        cores per DC compile                       (default 8)
#   DC_INIT         script that puts dc_shell-t in PATH (default /eda/scripts/init_design_vision)
#   CONDA_ENV       conda env providing fusesoc (default core-v-mini-mcu)
#   CVE2V_WT        git worktree of the CVE2-V design (default <repo>/../x-heep-seal-embedded-cve2v)
#
# Flow per configuration:
#   make clean-all -> make config-vicuna/mcu-gen -> make asic (FuseSoC setup)
#   -> one DC elaboration (checked: no errors, no unresolved references,
#      Vicuna present with the requested VREG_W / absent for CVE2V)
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

CVE2V_REV=25e43694d4731ad4991cffcb75469fde2a347d70   # same commit as scripts/fpga_eval
CVE2V_WT="${CVE2V_WT:-$(dirname "$REPO")/x-heep-seal-embedded-cve2v}"
CVE2V_VLEN=2048
CONDA_ENV="${CONDA_ENV:-core-v-mini-mcu}"
DC_INIT="${DC_INIT:-/eda/scripts/init_design_vision}"
VERIBLE_BIN=/software/x-heep/verible/v0.0-3253-gf85c768c/bin
PERIODS_VICUNA="${PERIODS_VICUNA:-15 14.5 14 13.5 13}"
PERIODS_CVE2V="${PERIODS_CVE2V:-14 10}"
MAX_JOBS="${MAX_JOBS:-3}"
MAX_JOBS_HIGH="${MAX_JOBS_HIGH:-1}"
DC_CORES="${DC_CORES:-8}"
ELAB_ONLY="${ELAB_ONLY:-0}"

# DC flow files copied into the CVE2-V worktree (it has no TSMC65 flow)
DC_FLOW_FILES=(dc_script.tcl set_libs.tcl set_constraints.tcl metrics_dc.tcl per_block_path_profile.tcl)

# ----------------------------------------------------------------------------- configurations
# Vicuna parameters, passed to BOTH `make config-vicuna` and `make mcu-gen`
# (mcu-gen depends on config-vicuna and would otherwise regenerate
# vproc_config.sv with the Makefile defaults).
# HIGH: VMEM_W=32 instead of 512 (XIF_MEM_W is fixed to 32 -> $fatal otherwise).
# TARGET_TECH is not read by the Makefile nor by the vproc_config generator.
# ASIC implementation options of Vicuna (hw/vendor/TU_Wien_vicuna/config.mk):
#   VREG_TYPE=VREG_ASIC  one flip-flop register file shared by all read ports
#                        (VREG_GENERIC keeps one copy per read/write port pair)
#   MUL_TYPE=MUL_GENERIC no FPGA DSP primitives
#   ASYNC_RESET=1        asynchronous rst_ni, like the rest of X-HEEP
VASIC="VREG_TYPE=VREG_ASIC MUL_TYPE=MUL_GENERIC ASYNC_RESET=1"
declare -A VPARAMS=(
  [LOW]="VPROC_CONFIG=compact VREG_W=128 VPORT_POLICY=some TARGET_TECH=asic $VASIC"
  [MEDIUM]="VPROC_CONFIG=dual VREG_W=512 VPORT_POLICY=few TARGET_TECH=asic $VASIC"
  [HIGH]="VPROC_CONFIG=triple VREG_W=2048 VMEM_W=32 VPORT_POLICY=some TARGET_TECH=asic $VASIC"
)
declare -A EXP_PIPES=([LOW]=1 [MEDIUM]=2 [HIGH]=3)
declare -A DESC=(
  [LOW]="Vicuna LOW: compact preset (1 pipeline, 32-bit), VLEN=128, VREG_ASIC, async reset, CV32E40X host with X-IF"
  [MEDIUM]="Vicuna MEDIUM: dual preset (2 pipelines), VLEN=512, VPORT_POLICY=few, VREG_ASIC, async reset, CV32E40X host with X-IF"
  [HIGH]="Vicuna HIGH: triple preset (3 pipelines), VLEN=2048, VPORT_POLICY=some (1024-bit ALU and MUL pipelines), VMEM_W=32, VREG_ASIC, async reset, CV32E40X host with X-IF"
  [CVE2V]="Baseline: CVE2 with vector extension (RV32VX=1, VLEN=${CVE2V_VLEN}), no Vicuna"
)
declare -A NOTE=(
  [HIGH]="VMEM_W=32: the X-IF memory interface (XIF_MEM_W) is fixed to 32 bits"
  [CVE2V]="commit ${CVE2V_REV:0:7} (tmp-vectorized-seal) + TSMC65 DC flow copied from the main tree"
)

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
  M_PARAMS="${VPARAMS[$CFG]:-CPU=cv32e20 MEMORY_BANKS=16 VLEN=$CVE2V_VLEN RV32VX=1}" \
  M_PERIODS="$PERIODS" M_RUNS="$(printf '%s ' "${RUN_STATUS[@]}")" \
  M_CMDS="$cmds" M_REV="$GIT_REV" M_DIRTY="$GIT_DIRTY" M_DIFF="$GIT_DIFF_SHA" \
  M_START="$START" M_END="$(ts)" M_DUR="$(( ( $(date +%s) - START_S ) / 60 ))" M_TREE="$TREE" \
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

vcfg_get() { grep -E "parameter .*\b$1\b[^=]*=" "$2" | head -1 | sed -E 's/^[^=]*= *([^;]*);.*/\1/'; }

check_vproc_config() {  # check_vproc_config <file>
  local f=$1 vreg pipes want_vreg
  want_vreg=$(sed -E 's/.*VREG_W=([0-9]+).*/\1/' <<<"${VPARAMS[$CFG]}")
  vreg=$(vcfg_get VREG_W "$f"); pipes=$(vcfg_get PIPE_CNT "$f")
  local vtype mtype arst
  vtype=$(vcfg_get VREG_TYPE "$f"); mtype=$(vcfg_get MUL_TYPE "$f"); arst=$(vcfg_get ASYNC_RESET "$f")
  if [ "$vreg" != "$want_vreg" ] || [ "$pipes" != "${EXP_PIPES[$CFG]}" ] || [ "$vtype" != VREG_ASIC ] \
     || [ "$mtype" != MUL_GENERIC ] || [ "$arst" != "1'b1" ]; then
    log "  vproc_config.sv mismatch: VREG_W=$vreg (want $want_vreg), PIPE_CNT=$pipes (want ${EXP_PIPES[$CFG]}),"
    log "    VREG_TYPE=$vtype (want VREG_ASIC), MUL_TYPE=$mtype (want MUL_GENERIC), ASYNC_RESET=$arst (want 1'b1)"
    return 1
  fi
  log "  vproc_config.sv OK: VREG_W=$vreg PIPE_CNT=$pipes PIPE_W=$(vcfg_get PIPE_W "$f") VREG_TYPE=$vtype MUL_TYPE=$mtype ASYNC_RESET=$arst"
}

# FuseSoC setup of the asic_synthesis target + source-list fixups
asic_setup() {
  run fusesoc_setup make asic || return 1
  [ -f "$SETUP_DIR/$READ_SRC" ] || { log "  FuseSoC setup produced no $READ_SRC"; return 1; }
  # The behavioural cve2_clock_gate (latch + AND) of the CVE2 core would
  # override the TSMC65 integrated clock-gate cell with the same module name.
  sed -i '/openhwgroup_cv32e20\/rtl\/cve2_clock_gate\.sv/d' "$SETUP_DIR/$READ_SRC"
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

# compile one clock period in its own copy of the setup dir (runs in background)
dc_compile() {  # dc_compile <period>
  local T=$1 rd="$CORE_BUILD/asic_T$1" od="$OUT/T$1"
  rm -rf "$rd" "$od"; mkdir -p "$rd" "$od"
  ( cd "$SETUP_DIR" && cp -a Makefile *.tcl generated "$REPO_TREE/$rd/" 2>/dev/null )
  mkdir -p "$rd/report"
  echo "(cd $rd && CLK_PERIOD=$T X_EXT=$XEXT PRECOMPILED_DDC=<elab>/precompiled.ddc PATH_PROFILE=0 ARCHIVE=0 DC_CORES=$DC_CORES make)" > "$od/command.txt"
  ( cd "$rd" && CLK_PERIOD=$T X_EXT=$XEXT PRECOMPILED_DDC="$REPO_TREE/$SETUP_DIR/report/precompiled.ddc" \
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

# ----------------------------------------------------------------------------- builds
build_vicuna() {
  TREE=$REPO; REPO_TREE=$REPO; XEXT=1; PERIODS=$PERIODS_VICUNA
  cd "$REPO" || return 1
  # shellcheck disable=SC2206
  local P=(${VPARAMS[$CFG]})
  run clean         make clean-all || return 1
  [ -d build ] && { log "  build/ still exists after clean-all"; return 1; }
  run config_vicuna make config-vicuna "${P[@]}" || return 1
  check_vproc_config hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv || return 1
  run mcu_gen       make mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 "${P[@]}" || return 1
  check_vproc_config hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv || return 1
  grep -q "CpuType = cv32e40x" hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv || { log "  CpuType != cv32e40x"; return 1; }
  grep -q "vproc_core" hw/core-v-mini-mcu/core_v_mini_mcu.sv || { log "  vproc_core not in core_v_mini_mcu.sv"; return 1; }
  cp hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv \
     hw/core-v-mini-mcu/core_v_mini_mcu.sv "$OUT/"
  local sha_before; sha_before=$(sha256sum hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv)
  asic_setup || return 1
  dc_elaborate || return 1
  # Vicuna must be in the elaborated design with the requested VREG_W
  # (vproc_vregfile_<VREG_TYPE: 2 = VREG_ASIC>_<VREG_W in hex>_...)
  local want; want=$(sed -E 's/.*VREG_W=([0-9]+).*/\1/' <<<"${VPARAMS[$CFG]}")
  local hex; hex=$(printf '%08x' "$want")
  grep -qE "vproc_vregfile_2_${hex}_" "$OUT/elab/reference_elab.rpt" \
    || { log "  elaborated design has no VREG_ASIC vproc_vregfile with VREG_W=$want (0x$hex)"; return 1; }
  log "  verified: Vicuna elaborated with VREG_W=$want, VREG_TYPE=VREG_ASIC"
  local jobs=$MAX_JOBS; [ "$CFG" = HIGH ] && jobs=$MAX_JOBS_HIGH
  run_periods "$jobs"; local rc=$?
  [ "$(sha256sum hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv)" = "$sha_before" ] \
    || { log "  vproc_config.sv changed during the build!"; return 1; }
  return $rc
}

overlay_cve2v() {  # add the TSMC65 DC flow to the CVE2-V worktree (reverted on exit)
  local wt=$CVE2V_WT
  [ -d "$wt/hw/asic/tsmc65" ] || cp -a "$REPO/hw/asic/tsmc65" "$wt/hw/asic/tsmc65"
  for f in "${DC_FLOW_FILES[@]}"; do cp -f "$REPO/scripts/synthesis/dc_shell/$f" "$wt/scripts/synthesis/dc_shell/$f"; done
  python3 - "$wt/core-v-mini-mcu.core" <<'EOF' || return 1
import sys
p = sys.argv[1]; s = open(p).read()
if "ip-asic-tsmc65" not in s:
    s = s.replace("  ip-asic:\n    depend:\n    - technology::prim_mytech\n",
                  "  ip-asic:\n    depend:\n    - technology::prim_mytech\n\n"
                  "  ip-asic-tsmc65:\n    depend:\n    - polito:vlsi:prim-tsmc65\n", 1)
    i = s.index("  asic_synthesis:")
    j = s.index("    - ip-asic\n", i)
    s = s[:j] + "    - ip-asic-tsmc65\n" + s[j + len("    - ip-asic\n"):]
    open(p, "w").write(s)
assert "ip-asic-tsmc65" in s
EOF
  OVERLAY_ACTIVE=1
  log "  TSMC65 DC flow copied into $wt (core file patched: asic_synthesis uses polito:vlsi:prim-tsmc65)"
}

restore_cve2v() {
  [ "${OVERLAY_ACTIVE:-0}" = 1 ] || return 0
  local wt=$CVE2V_WT
  git -C "$wt" checkout -q -- core-v-mini-mcu.core scripts/synthesis/dc_shell 2>/dev/null
  for f in "${DC_FLOW_FILES[@]}"; do
    git -C "$wt" ls-files --error-unmatch "scripts/synthesis/dc_shell/$f" >/dev/null 2>&1 || rm -f "$wt/scripts/synthesis/dc_shell/$f"
  done
  git -C "$wt" ls-files --error-unmatch hw/asic/tsmc65 >/dev/null 2>&1 || rm -rf "$wt/hw/asic/tsmc65"
  OVERLAY_ACTIVE=0
  echo "[$(ts)] restored CVE2-V worktree (DC flow overlay removed)"
}

build_cve2v() {
  TREE=$CVE2V_WT; REPO_TREE=$CVE2V_WT; XEXT=0; PERIODS=$PERIODS_CVE2V
  [ -d "$CVE2V_WT" ] || { log "  CVE2-V worktree $CVE2V_WT not found"; return 1; }
  cd "$CVE2V_WT" || return 1
  [ "$(git rev-parse HEAD)" = "$CVE2V_REV" ] || { log "  worktree is not at $CVE2V_REV"; return 1; }
  GIT_REV=$(git rev-parse --short HEAD)
  run clean   make clean-all || return 1
  [ -d build ] && { log "  build/ still exists after clean-all"; return 1; }
  run mcu_gen make mcu-gen CPU=cv32e20 MEMORY_BANKS=16 VLEN=$CVE2V_VLEN RV32VX=1 || return 1
  # git state of the RTL actually built (before the DC flow overlay)
  GIT_DIRTY=$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo 1 || echo 0)
  GIT_DIFF_SHA=$(git diff HEAD | sha256sum | cut -c1-64)
  log "  worktree after mcu-gen: $([ "$GIT_DIRTY" = 0 ] && echo "identical to ${CVE2V_REV:0:7}" || echo "differs from ${CVE2V_REV:0:7}")"
  local pkg=hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv
  grep -q "CpuType = cv32e20;" $pkg && grep -q "VLEN = $CVE2V_VLEN;" $pkg && grep -q "RV32VX = 1'b1" $pkg \
    || { log "  generated core_v_mini_mcu_pkg.sv does not match CPU=cv32e20 VLEN=$CVE2V_VLEN RV32VX=1"; return 1; }
  if grep -rq "vproc_core" hw/core-v-mini-mcu/*.sv hw/system/*.sv; then log "  unexpected Vicuna reference"; return 1; fi
  cp $pkg hw/core-v-mini-mcu/core_v_mini_mcu.sv hw/core-v-mini-mcu/cpu_subsystem.sv "$OUT/"
  overlay_cve2v || return 1
  asic_setup || return 1
  dc_elaborate || return 1
  if grep -q "vproc_" "$OUT/elab/reference_elab.rpt"; then log "  Vicuna modules found in the CVE2-V design"; return 1; fi
  grep -qE "cve2_" "$OUT/elab/reference_elab.rpt" || { log "  no cve2_ modules in the elaborated design"; return 1; }
  log "  verified: CVE2 elaborated, no Vicuna modules"
  run_periods "$MAX_JOBS"; local rc=$?
  restore_cve2v
  return $rc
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
log "configurations: ${CONFIGS[*]}   periods Vicuna: $PERIODS_VICUNA   CVE2V: $PERIODS_CVE2V"
log "parallel compiles: $MAX_JOBS (HIGH: $MAX_JOBS_HIGH), $DC_CORES cores each   ELAB_ONLY=$ELAB_ONLY"
echo "$DC_VERSION" > "$RESULTS_DIR/dc_version.txt"

# --- snapshot of the main tree (the Vicuna integration is uncommitted)
cd "$REPO"
MAIN_REV=$(git rev-parse --short HEAD)
MAIN_DIRTY=$([ -n "$(git status --porcelain --untracked-files=no)" ] && echo 1 || echo 0)
git diff HEAD > "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch"
MAIN_DIFF_SHA=$(sha256sum < "$RESULTS_DIR/main_tree_vs_${MAIN_REV}.patch" | cut -c1-64)
mkdir -p "$RESULTS_DIR/dc_flow"
cp scripts/synthesis/dc_shell/*.tcl "$RESULTS_DIR/dc_flow/"
ORIG_VCFG="$RESULTS_DIR/.orig_vproc_config.sv"
cp hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv "$ORIG_VCFG"
trap 'restore_cve2v; cp -f "$ORIG_VCFG" "$REPO/hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv" && echo "[$(ts)] restored original vproc_config.sv"' EXIT

# --- keep the reports of whatever was synthesized before (clean-all deletes them)
if [ -f "$REPO/$SETUP_DIR/report/qor.rpt" ] && [ ! -d "$RESULTS_DIR/_previous_build" ]; then
  mkdir -p "$RESULTS_DIR/_previous_build"
  cp "$REPO/$SETUP_DIR"/report/{qor,area,power,clocks,timing_index200}.rpt "$RESULTS_DIR/_previous_build/" 2>/dev/null
  log "archived reports of the previous ASIC build in _previous_build/"
fi

declare -A RESULT
for CFG in "${CONFIGS[@]}"; do
  OUT="$RESULTS_DIR/$CFG"; rm -rf "$OUT"; mkdir -p "$OUT/logs"
  CMDS=(); RUN_STATUS=(); START=$(ts); START_S=$(date +%s); PERIODS=""; XEXT=""
  GIT_REV=$MAIN_REV; GIT_DIRTY=$MAIN_DIRTY; GIT_DIFF_SHA=$MAIN_DIFF_SHA
  log "==================== $CFG: ${DESC[$CFG]}"
  if [ "$CFG" = CVE2V ]; then build_cve2v; else build_vicuna; fi
  rc=$?
  restore_cve2v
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
