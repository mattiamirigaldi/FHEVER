#!/usr/bin/env bash
# =============================================================================
# Scalar profile of SEAL-Embedded on X-HEEP's host core (CV32E40X), in
# Verilator: where the cycles of one message go, for symmetric and asymmetric
# encryption, split into encoding, sampling and encryption steps.
#
# For every requested ring degree N and library version it builds three
# firmwares (scalar code only) and simulates them in parallel:
#   encode  ckks_encode_base(), step by step (placement, [root table copy],
#           IFFT, scaling/rounding)
#   sym     ckks_sym_init() + ckks_encode_encrypt_sym() for every prime
#           (library call, then the same steps timed one by one)
#   asym    ckks_asym_init() step by step + ckks_encode_encrypt_asym() for
#           every prime (library call, then the steps)
# and writes, in scripts/seal_benchmark/output/:
#   se_profile_n<N>_<version>.md    summary: shares and per-step cycles
#   se_profile_n<N>_<version>.svg   pie charts (symmetric, asymmetric)
#
# Library versions (sw/SEAL_embedded/lib/user_defines.h):
#   balanced  the library defaults: IFFT roots computed on the fly (sin/cos),
#             NTT roots computed once per prime ("one-shot"), index map
#             computed once
#   fast      IFFT roots and NTT roots (with Shoup quotients, lazy butterflies)
#             loaded: copied from the adapter's tables in
#             sw/SEAL_embedded/params/n<N>/ (SE_IFFT_TYPE 1, SE_NTT_TYPE 3,
#             SE_DATA_LOAD_TYPE 1)
#
# Hardware: X-HEEP with the LOW Vicuna configuration (compact, VLEN 128),
# which stays idle; its own work tree build/seal_bench_work/SCALAR, so it can
# run next to profile_vectorized_se_encryption.sh. Simulations share the JOBS
# limit with every other benchmark script on the machine.
#
# Usage:
#   seal_embedded_profile.sh -n 1024 -v balanced
#   seal_embedded_profile.sh -n "1024 2048 4096" -v "balanced fast"
#
# Options:
#   -n, --n "N..."          ring degrees: 1024 2048 4096          (required)
#   -v, --version "V..."    balanced and/or fast                  (required)
#   -j, --jobs J            max parallel simulations   (default: nproc - 2)
#   --verify                also run the library's ckks_encode_base and
#                           ckks_asym_init once and check that the timed steps
#                           give the same result (encode and asym jobs take
#                           about twice as long)
#   -o, --output DIR        where the md/svg go (default scripts/seal_benchmark/output)
#   --rebuild-hw            rebuild the Verilator model even if it exists
#   --sim-timeout T         per-simulation limit, e.g. 12h (default: none)
#   --report-only DIR       only (re)write the summaries from a log folder
#                           (build/seal_profile/<run>)
#
# Approximate simulation time (longest of the three jobs, about 0.45 M
# simulated cycles per minute): N = 1024 about 30 min; N = 2048 about 1 h;
# N = 4096 about 3.5 h (balanced) and 3 h (fast).
#
# Logs: build/seal_profile/<date>/n<N>_<version>/<job>/{uart0,sim,fw_build}.log
# Environment: CONDA_ENV, RISCV, VERILATOR, VERIBLE, WORK_DIR (see common.sh).
# =============================================================================
set -uo pipefail

# shellcheck source=common.sh
source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/common.sh"

usage() { sed -n '3,/^# =====/p' "${BASH_SOURCE[0]}" | sed '$d; s/^# \{0,1\}//'; exit "${1:-0}"; }

NS="" VERSIONS="" VERIFY=0 REBUILD_HW=0 REPORT_ONLY=""
OUT_DIR=$SEAL_BENCH_DIR/output
while [[ $# -gt 0 ]]; do
    case "$1" in
        -n|--n)        NS=$2; shift 2 ;;
        -v|--version)  VERSIONS=$2; shift 2 ;;
        -j|--jobs)     JOBS=$2; shift 2 ;;
        --verify)      VERIFY=1; shift ;;
        -o|--output)   OUT_DIR=$2; shift 2 ;;
        --rebuild-hw)  REBUILD_HW=1; shift ;;
        --sim-timeout) SIM_TIMEOUT=$2; shift 2 ;;
        --report-only) REPORT_ONLY=$2; shift 2 ;;
        -h|--help)     usage 0 ;;
        *) echo "unknown option '$1' (see --help)" >&2; exit 1 ;;
    esac
done

# Library settings of each version (-D overrides of user_defines.h).
declare -A VERSION_FLAGS=(
    [balanced]=""
    [fast]="-DSE_IFFT_TYPE=1 -DSE_NTT_TYPE=3 -DSE_DATA_LOAD_TYPE=1"
)
# Jobs of one (N, version) and what they select.
JOB_NAMES=(encode sym asym)
declare -A JOB_SELECT=(
    [encode]="prof_encode"
    [sym]="prof_sample_sym+sym"
    [asym]="prof_sample_asym+asym"
)

# Writes the summary of one (N, version) from its job folder.
report() {   # report <run_dir> <n> <version>
    local dir=$1/n$2_$3
    mkdir -p "$OUT_DIR"
    python3 "$APP_DIR/scripts/profile_to_md.py" --n "$2" --version "$3" \
        --md "$OUT_DIR/se_profile_n$2_$3.md" --svg "$OUT_DIR/se_profile_n$2_$3.svg" \
        --meta "$dir/meta.txt" "$dir"/*/uart0.log
}

if [[ -n "$REPORT_ONLY" ]]; then
    run=$(cd "$REPORT_ONLY" && pwd) || exit 1
    rc=0
    for d in "$run"/n*_*/; do
        b=$(basename "$d"); n=${b%%_*}; n=${n#n}; v=${b#*_}
        report "$run" "$n" "$v" || rc=1
    done
    exit $rc
fi

[[ -n "$NS" && -n "$VERSIONS" ]] || { echo "give -n and -v (see --help)" >&2; exit 1; }
for n in $NS; do [[ "$n" =~ ^(1024|2048|4096)$ ]] || { echo "-n: 1024, 2048 or 4096" >&2; exit 1; }; done
for v in $VERSIONS; do [[ -n "${VERSION_FLAGS[$v]+x}" ]] || { echo "-v: balanced or fast" >&2; exit 1; }; done
for n in $NS; do
    [[ -d "$REPO/sw/SEAL_embedded/params/n$n" ]] || {
        echo "missing sw/SEAL_embedded/params/n$n (adapter output, see Seal_embedded_readme.md)" >&2
        exit 1
    }
done

RUN_DIR=$REPO/build/seal_profile/$(date +%Y%m%d_%H%M%S)
mkdir -p "$RUN_DIR" "$WORK_DIR" "$OUT_DIR"
OUT_DIR="$(cd "$OUT_DIR" && pwd)"
WORK_DIR="$(cd "$WORK_DIR" && pwd)"
STATUS_FILE=$RUN_DIR/status.txt
setup_env

TREE=$WORK_DIR/SCALAR
read -r VPROC VREG VPORT <<<"$(config_params LOW)"
log "SEAL-Embedded scalar profile: N=\"$NS\" versions=\"$VERSIONS\" verify=$VERIFY JOBS=$JOBS"
log "logs: $RUN_DIR"

log "syncing $TREE, generating hardware (Verilator model: rebuilt only if needed)"
if ! with_tree_lock "$TREE" prepare_tree "$TREE" "$VPROC" "$VREG" "$VPORT" \
        "$RUN_DIR/hw_build.log" "$REBUILD_HW"; then
    log "FAILED hardware build, see $RUN_DIR/hw_build.log"
    exit 1
fi
BIN=$(snapshot_sim "$TREE" "$RUN_DIR/.sim") || { log "no simulator binary"; exit 1; }
log "Verilator model ready"

build_job() {   # build_job <job> <n> <version> <dir>
    local sel flags
    sel=$(select_of "${JOB_SELECT[$1]}") || return 1
    flags="-DBENCH_SELECT=$sel -DBENCH_N=$2 -DBENCH_REPS=1 -DBENCH_ENCODE=0"
    flags+=" -DBENCH_SCALAR_ONLY=1 -DBENCH_PROF_VERIFY=$VERIFY -DRVV_LMUL=1 -DRVV_MAX_VLEN=$VREG"
    # -fdata-sections: lets the linker drop the precomputed tables a job does
    # not use (fast setting, N = 4096: the IFFT table alone is 64 KB)
    flags+=" -fdata-sections ${VERSION_FLAGS[$3]}"
    build_firmware "$TREE" "$4" "$flags" "$2"
}

# One (N, version): its three simulations, then its summary.
run_point() {   # run_point <n> <version>
    local n=$1 v=$2 dir=$RUN_DIR/n$1_$2 job pids=()
    for job in "${JOB_NAMES[@]}"; do
        [[ -f "$dir/$job/main.hex" ]] || continue
        run_in_slot run_sim "n$n/$v/$job" "$dir/$job" "$BIN" &
        pids+=($!)
    done
    wait "${pids[@]}" 2>/dev/null
    if report "$RUN_DIR" "$n" "$v" >>"$STATUS_FILE" 2>&1; then
        log "n$n/$v: summary $OUT_DIR/se_profile_n${n}_$v.md"
    else
        log "n$n/$v: FAILED to write the summary (see $STATUS_FILE)"
    fi
}

# Firmware first (one tree, sequential), then all simulations.
points=()
for n in $NS; do
    for v in $VERSIONS; do
        dir=$RUN_DIR/n${n}_$v
        mkdir -p "$dir"
        {
            echo "date: $(date '+%Y-%m-%d %H:%M')"
            echo "repo: $(git -C "$REPO" rev-parse --short HEAD) + uncommitted changes (sha256 of diff: $(git -C "$REPO" diff HEAD | sha256sum | cut -c1-12))"
            echo "hardware: X-HEEP, CV32E40X + Vicuna $VPROC/$VREG/$VPORT (idle), Verilator"
            echo "library flags: ${VERSION_FLAGS[$v]:-none (user_defines.h defaults)}"
        } >"$dir/meta.txt"
        for job in "${JOB_NAMES[@]}"; do
            mkdir -p "$dir/$job"
            if ! with_tree_lock "$TREE" build_job "$job" "$n" "$v" "$dir/$job"; then
                log "n$n/$v/$job: FAILED firmware build, see $dir/$job/fw_build.log"
            fi
        done
        points+=("$n $v")
    done
done

pids=()
for p in "${points[@]}"; do
    run_point $p &
    pids+=($!)
done
wait "${pids[@]}" 2>/dev/null
rm -rf "${RUN_DIR:?}/.sim"
grep -h '^HEAP,' "$RUN_DIR"/*/*/uart0.log 2>/dev/null | sort -t, -k2 -n | tail -1 |
    awk -F, '{printf "peak heap use: %d of %d bytes\n", $2, $3}' | tee -a "$STATUS_FILE"
log "all done: summaries in $OUT_DIR"
