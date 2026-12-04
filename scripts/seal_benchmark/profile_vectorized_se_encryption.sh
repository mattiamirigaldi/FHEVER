#!/usr/bin/env bash
# =============================================================================
# Vectorized SEAL-Embedded encryption on X-HEEP + Vicuna, in Verilator:
# the whole encryption (symmetric and asymmetric) and all its sub-kernels,
# vector (RVV) against the scalar library, for ONE Vicuna configuration.
#
#   1. syncs the repository to the configuration's work tree
#      (build/seal_bench_work/<CFG>), generates the hardware and builds the
#      Verilator model (reused if already built for the same configuration),
#   2. builds one firmware per (benchmark, N, LMUL) and runs them as parallel
#      simulations (at most JOBS at a time, shared with every other benchmark
#      script running on the machine),
#   3. writes REPORT.md (results tables) in the results folder.
#
# Usage:
#   profile_vectorized_se_encryption.sh --config LOW --lmul "1 2 4" --ntt kl_lazy
#   profile_vectorized_se_encryption.sh --config HIGH --lmul 2 --ntt kl_reuse -n 1024 --benches kernels
#   profile_vectorized_se_encryption.sh --vproc dual --vreg-w 1024 --vport some --lmul 4
#   profile_vectorized_se_encryption.sh --report-only <RESULTS_DIR>
#
# Options:
#   -c, --config NAME     preset: LOW (compact, 128, some), MEDIUM (dual, 512,
#                         few), HIGH (triple, 2048, some)
#   --vproc P --vreg-w W --vport V
#                         custom Vicuna configuration (VPROC_CONFIG = compact |
#                         dual | triple, VREG_W = VLEN in bits, VPORT_POLICY =
#                         few | some | many); with --config, overrides the preset.
#                         Named <P>_<W>_<V> unless --config gives a name.
#   -l, --lmul "L..."     RVV_LMUL values, 1 2 4                   (default "4")
#   --ntt V               NTT of the vector encryption: kl_v1, kl_reuse,
#                         kl_lazy (default: the one set in kernels/ntt/rvv_ntt.h)
#   -n, --n "N..."        ring degrees                (default "1024 2048 4096")
#   -b, --benches "B..."  jobs per (N, LMUL)          (default "kernels sym asym")
#                         kernels = all kernels in one job; sym, asym = whole
#                         encryption + per-step breakdown; single kernels:
#                         add_mod neg_mod mul_mod ntt_shoup ntt ntt_ct ntt_fast;
#                         ntt_variants (or ntt_kl_v1 ntt_kl_reuse ntt_kl_lazy
#                         ntt_ct_fast) = NTT variants vs the scalar fast NTT.
#                         "a+b" runs several benchmarks in ONE simulation.
#   -j, --jobs J          max parallel simulations     (default: nproc - 2)
#   -r, --results DIR     results folder
#                         (default seal_bench_results/<CFG>_m<LMULs>_<ntt>_<date>)
#   --reps R              repetitions per measurement  (default 1: no caches,
#                         runs are deterministic)
#   --rebuild-hw          rebuild the Verilator model even if it exists
#   --sim-timeout T       per-simulation limit, e.g. 12h (default: none)
#   --report-only DIR     only (re)generate DIR/REPORT.md
#
# Environment: CONDA_ENV, RISCV, VERILATOR, VERIBLE, WORK_DIR (see common.sh).
#
# Results:
#   <RESULTS>/config.txt                 configuration, options, repo state
#   <RESULTS>/hw_build.log               hardware generation + Verilator build
#   <RESULTS>/<job>_n<N>_m<LMUL>/uart0.log   benchmark output (RES lines)
#   <RESULTS>/<job>_n<N>_m<LMUL>/sim.log     simulator output
#   <RESULTS>/<CFG>.log                  all RES / MEM / HEAP lines
#   <RESULTS>/REPORT.md                  results tables
#   <RESULTS>/status.txt                 progress, one line per event
# =============================================================================
set -uo pipefail

# shellcheck source=common.sh
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/common.sh"

usage() { sed -n '2,/^# =====/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'; exit "${1:-0}"; }

CFG="" VPROC="" VREG="" VPORT=""
LMUL="4" NTT="" N="1024 2048 4096" BENCHES="kernels sym asym"
RESULTS_DIR="" REPS=1 REBUILD_HW=0 REPORT_ONLY=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        -c|--config)   CFG=$2; shift 2 ;;
        --vproc)       VPROC=$2; shift 2 ;;
        --vreg-w)      VREG=$2; shift 2 ;;
        --vport)       VPORT=$2; shift 2 ;;
        -l|--lmul)     LMUL=$2; shift 2 ;;
        --ntt)         NTT=$2; shift 2 ;;
        -n|--n)        N=$2; shift 2 ;;
        -b|--benches)  BENCHES=$2; shift 2 ;;
        -j|--jobs)     JOBS=$2; shift 2 ;;
        -r|--results)  RESULTS_DIR=$2; shift 2 ;;
        --reps)        REPS=$2; shift 2 ;;
        --rebuild-hw)  REBUILD_HW=1; shift ;;
        --sim-timeout) SIM_TIMEOUT=$2; shift 2 ;;
        --report-only) REPORT_ONLY=$2; shift 2 ;;
        -h|--help)     usage 0 ;;
        *) echo "unknown option '$1' (see --help)" >&2; exit 1 ;;
    esac
done

make_report() {
    local logs=("$RESULTS_DIR"/*.log)
    [[ -e "${logs[0]}" ]] || { echo "no logs in $RESULTS_DIR"; return 1; }
    local res=()
    for f in "${logs[@]}"; do
        [[ "$(basename "$f")" =~ ^(status|hw_build)\. ]] || res+=("$f")
    done
    {
        echo "# SEAL_embedded_rvv: Verilator results"
        echo
        echo "Generated $(date '+%Y-%m-%d %H:%M') from \`$RESULTS_DIR\`."
        echo
        [[ -f "$RESULTS_DIR/config.txt" ]] && sed 's/^/    /' "$RESULTS_DIR/config.txt" && echo
        # ELFs: code size of the NTT functions (memory table)
        python3 "$APP_DIR/scripts/bench_to_md.py" "${res[@]}" --elf "$RESULTS_DIR"/*/main.elf
    } >"$RESULTS_DIR/REPORT.md"
    echo "report: $RESULTS_DIR/REPORT.md"
}

if [[ -n "$REPORT_ONLY" ]]; then
    RESULTS_DIR="$(cd "$REPORT_ONLY" && pwd)" || exit 1
    make_report
    exit $?
fi

# ---- configuration ----------------------------------------------------------
if [[ -n "$CFG" ]] && preset=$(config_params "$CFG"); then
    read -r p_vproc p_vreg p_vport <<<"$preset"
    VPROC=${VPROC:-$p_vproc} VREG=${VREG:-$p_vreg} VPORT=${VPORT:-$p_vport}
fi
[[ -n "$VPROC" && -n "$VREG" && -n "$VPORT" ]] || {
    echo "give --config LOW|MEDIUM|HIGH, or --vproc, --vreg-w and --vport (see --help)" >&2
    exit 1
}
[[ "$VPROC" =~ ^(compact|dual|triple)$ ]] || { echo "--vproc: compact, dual or triple" >&2; exit 1; }
[[ "$VPORT" =~ ^(few|some|many)$ ]] || { echo "--vport: few, some or many" >&2; exit 1; }
[[ "$VREG" =~ ^[0-9]+$ ]] || { echo "--vreg-w: VLEN in bits, e.g. 128" >&2; exit 1; }
CFG=${CFG:-${VPROC}_${VREG}_${VPORT}}
for l in $LMUL; do [[ "$l" =~ ^(1|2|4)$ ]] || { echo "--lmul: 1, 2 or 4" >&2; exit 1; }; done
NTT_DEF=""
if [[ -n "$NTT" ]]; then
    NTT=${NTT,,}
    [[ "$NTT" =~ ^(kl_v1|kl_reuse|kl_lazy)$ ]] || { echo "--ntt: kl_v1, kl_reuse or kl_lazy" >&2; exit 1; }
    NTT_DEF="-DRVV_NTT=RVV_NTT_${NTT^^}"
fi
for b in $BENCHES; do
    for part in ${b//+/ }; do
        [[ -n "${SELECT[$part]:-}" && "$part" != prof_* && "$part" != encode ]] || {
            echo "unknown benchmark '$part' (scalar profile: seal_embedded_profile.sh)" >&2
            exit 1
        }
    done
done

RESULTS_DIR=${RESULTS_DIR:-$REPO/seal_bench_results/${CFG}_m${LMUL// /-}_${NTT:-default}_$(date +%Y%m%d_%H%M%S)}
mkdir -p "$RESULTS_DIR" "$WORK_DIR"
RESULTS_DIR="$(cd "$RESULTS_DIR" && pwd)"   # absolute: simulations run in their job folder
WORK_DIR="$(cd "$WORK_DIR" && pwd)"
STATUS_FILE=$RESULTS_DIR/status.txt
setup_env

TREE=$WORK_DIR/$CFG
{
    echo "config:   $CFG (VPROC_CONFIG=$VPROC VREG_W=$VREG VPORT_POLICY=$VPORT)"
    echo "LMUL=\"$LMUL\" NTT=${NTT:-default (rvv_ntt.h)} N=\"$N\" BENCHES=\"$BENCHES\" REPS=$REPS"
    echo "repo:     $(git -C "$REPO" rev-parse HEAD) + uncommitted changes (sha256 of diff: $(git -C "$REPO" diff HEAD | sha256sum | cut -c1-12))"
} >"$RESULTS_DIR/config.txt"
log "vectorized SE encryption: $CFG LMUL=\"$LMUL\" NTT=${NTT:-default} N=\"$N\" benches=\"$BENCHES\" JOBS=$JOBS"
log "results: $RESULTS_DIR"

# ---- 1. hardware -------------------------------------------------------------
log "$CFG: syncing $TREE, generating hardware (Verilator model: rebuilt only if needed)"
if ! with_tree_lock "$TREE" prepare_tree "$TREE" "$VPROC" "$VREG" "$VPORT" \
        "$RESULTS_DIR/hw_build.log" "$REBUILD_HW"; then
    log "$CFG: FAILED hardware build, see $RESULTS_DIR/hw_build.log"
    exit 1
fi
cp "$TREE/hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv" "$RESULTS_DIR/"
BIN=$(snapshot_sim "$TREE" "$RESULTS_DIR/.sim") || { log "$CFG: no simulator binary"; exit 1; }
log "$CFG: Verilator model ready"

# ---- 2. firmware + simulations ----------------------------------------------
build_job() {   # build_job <job> <n> <lmul> <dir>
    local sel flags
    sel=$(select_of "$1") || return 1
    # RVV_MAX_VLEN = VLEN of this configuration: static buffers sized exactly
    flags="-DBENCH_SELECT=$sel -DBENCH_N=$2 -DBENCH_REPS=$REPS -DBENCH_ENCODE=0 -DRVV_LMUL=$3 -DRVV_MAX_VLEN=$VREG $NTT_DEF"
    build_firmware "$TREE" "$4" "$flags"
}

pids=()
for l in $LMUL; do
    for n in $N; do
        for job in $BENCHES; do
            name=${job}_n${n}_m${l}
            mkdir -p "$RESULTS_DIR/$name"
            if ! with_tree_lock "$TREE" build_job "$job" "$n" "$l" "$RESULTS_DIR/$name"; then
                log "$CFG/$name: FAILED firmware build, see $RESULTS_DIR/$name/fw_build.log"
                continue
            fi
            run_in_slot run_sim "$CFG/$name" "$RESULTS_DIR/$name" "$BIN" &
            pids+=($!)
        done
    done
done
wait "${pids[@]}" 2>/dev/null
cat "$RESULTS_DIR"/*/uart0.log 2>/dev/null | grep -aE '^(RES|MEM|HEAP),' >"$RESULTS_DIR/$CFG.log"
rm -rf "${RESULTS_DIR:?}/.sim"

# ---- 3. report ---------------------------------------------------------------
make_report
grep -h '^HEAP,' "$RESULTS_DIR/$CFG.log" | sort -t, -k2 -n | tail -1 |
    awk -F, '{printf "peak heap use: %d of %d bytes\n", $2, $3}' | tee -a "$STATUS_FILE"
log "all done"
