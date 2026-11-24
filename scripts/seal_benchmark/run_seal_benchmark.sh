#!/usr/bin/env bash
# =============================================================================
# SEAL_embedded_rvv benchmark in Verilator, for several Vicuna configurations.
#
# For each configuration (LOW / MEDIUM / HIGH, see CONFIGS below):
#   1. copies the repository to its own work tree (config-vicuna and mcu-gen
#      rewrite generated files, so configurations cannot share one tree),
#   2. generates the hardware and builds the Verilator model,
#   3. builds one firmware per (benchmark, N) and runs them as parallel
#      simulations. Benchmarks: kernels | sym (ckks_encode_encrypt_sym) |
#      asym (ckks_encode_encrypt_asym); N: 1024 2048 4096.
# Additionally one "encode" job per N (ckks_encode_base, scalar, identical on
# every configuration) runs on the first configuration.
#
# Configurations build in parallel; at most JOBS simulations run at a time.
# When everything is done, REPORT.md (the README results table) is generated.
#
# Usage (from anywhere, ideally inside tmux / nohup):
#   scripts/seal_benchmark/run_seal_benchmark.sh                 # LOW MEDIUM HIGH
#   scripts/seal_benchmark/run_seal_benchmark.sh MEDIUM          # subset
#   N=1024 BENCHES=kernels scripts/seal_benchmark/run_seal_benchmark.sh   # quick run
#   scripts/seal_benchmark/run_seal_benchmark.sh --report-only <RESULTS_DIR>
#
# Environment overrides:
#   N            ring degrees, space separated        (default "1024 2048 4096")
#   REPS         repetitions per measurement          (default 1: no caches,
#                                                      runs are deterministic)
#   LMUL         RVV_LMUL of the kernels: 1, 2, 4     (default 4)
#   BENCHES      jobs per configuration               (default "kernels sym asym")
#   ENCODE_JOB   1 = also time ckks_encode_base once  (default 1)
#   JOBS         max parallel simulations             (default: nproc - 2)
#   RESULTS_DIR  results folder     (default <repo>/seal_bench_results/<timestamp>)
#   WORK_DIR     per-config trees   (default <repo>/build/seal_bench_work)
#   SIM_TIMEOUT  per-simulation limit, e.g. 12h       (default: none)
#   CONDA_ENV    conda env with fusesoc etc.          (default core-v-mini-mcu)
#   RISCV        RISC-V toolchain                     (default ~/tools/riscv)
#   VERILATOR    Verilator bin directory              (default /tools/verilator/4.210/bin)
#   VERIBLE      Verible bin directory, used by mcu-gen
#                (default ~/software/verible/v0.0-3509-gc0a11ef3/bin)
#
# Results:
#   <RESULTS_DIR>/<CFG>/hw_build.log         hardware generation + Verilator build
#   <RESULTS_DIR>/<CFG>/<job>_n<N>/uart0.log benchmark output (RES lines)
#   <RESULTS_DIR>/<CFG>/<job>_n<N>/sim.log   simulator output
#   <RESULTS_DIR>/<CFG>.log                  all RES lines of the configuration
#   <RESULTS_DIR>/REPORT.md                  results table
#   <RESULTS_DIR>/status.txt                 progress, one line per event
# =============================================================================
set -uo pipefail

# -----------------------------------------------------------------------------
# Vicuna configurations: NAME  VPROC_CONFIG  VREG_W  VPORT_POLICY
# Multiplier pipeline width follows from these (Vicuna config.mk):
#   compact: 32 bit;  dual/triple: VREG_W/4 (few), VREG_W/2 (some), VREG_W (many)
# -----------------------------------------------------------------------------
CONFIGS=(
    "LOW     compact  128   some"
    "MEDIUM  dual     512   few"
    "HIGH    triple   2048  some"
)

SELF_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(git -C "$SELF_DIR" rev-parse --show-toplevel)"
APP=SEAL_embedded_rvv
APP_DIR=$REPO/sw/applications/$APP
SIM_REL=build/openhwgroup.org_systems_core-v-mini-mcu_0/sim-verilator

N="${N:-1024 2048 4096}"
REPS="${REPS:-1}"
LMUL="${LMUL:-4}"
BENCHES="${BENCHES:-kernels sym asym}"
ENCODE_JOB="${ENCODE_JOB:-1}"
JOBS="${JOBS:-$(( $(nproc) > 3 ? $(nproc) - 2 : 1 ))}"
RESULTS_DIR="${RESULTS_DIR:-$REPO/seal_bench_results/$(date +%Y%m%d_%H%M%S)}"
WORK_DIR="${WORK_DIR:-$REPO/build/seal_bench_work}"
SIM_TIMEOUT="${SIM_TIMEOUT:-}"
CONDA_ENV="${CONDA_ENV:-core-v-mini-mcu}"
RISCV="${RISCV:-$HOME/tools/riscv}"
VERILATOR="${VERILATOR:-/tools/verilator/4.210/bin}"
VERIBLE="${VERIBLE:-$HOME/software/verible/v0.0-3509-gc0a11ef3/bin}"

# BENCH_SELECT mask for each job (see bench_config.h)
declare -A SELECT=(
    [kernels]=BENCH_SEL_KERNELS
    [sym]=BENCH_SEL_ENCRYPT_SYM
    [asym]=BENCH_SEL_ENCRYPT_ASYM
    [encode]=BENCH_SEL_ENCODE
)

log() { echo "[$(date +%H:%M:%S)] $*" | tee -a "$RESULTS_DIR/status.txt"; }

# -----------------------------------------------------------------------------
# Environment: conda first (pyenv shadows it and hjson is then missing),
# then the RISC-V toolchain, Verilator and Verible (paths as in private/init_heep).
# -----------------------------------------------------------------------------
setup_env() {
    local conda_base
    conda_base="$(conda info --base 2>/dev/null || echo "$HOME/miniconda3")"
    # shellcheck disable=SC1091
    source "$conda_base/etc/profile.d/conda.sh"
    conda activate "$CONDA_ENV"
    export PATH="$conda_base/envs/$CONDA_ENV/bin:$RISCV/bin:$VERILATOR:$VERIBLE:$PATH"
    local tool
    for tool in fusesoc verilator verible-verilog-format riscv32-unknown-elf-gcc; do
        command -v "$tool" >/dev/null || { echo "ERROR: $tool not found in PATH" >&2; exit 1; }
    done
    export RISCV
}

# -----------------------------------------------------------------------------
# Simulation slots: at most JOBS simulations at once (flock on slot files).
# -----------------------------------------------------------------------------
run_in_slot() {   # run_in_slot <command...>
    local slot
    while true; do
        for ((slot = 0; slot < JOBS; slot++)); do
            exec {fd}>"$RESULTS_DIR/.slot$slot"
            if flock -n "$fd"; then
                "$@"
                local rc=$?
                flock -u "$fd"
                exec {fd}>&-
                return $rc
            fi
            exec {fd}>&-
        done
        sleep 10
    done
}

# -----------------------------------------------------------------------------
# One configuration: tree copy -> hardware -> firmware -> simulations
# -----------------------------------------------------------------------------
build_firmware() {   # build_firmware <tree> <job> <n> <out_dir>
    local tree=$1 job=$2 n=$3 out=$4
    local flags="-DBENCH_SELECT=${SELECT[$job]} -DBENCH_N=$n -DBENCH_REPS=$REPS -DBENCH_ENCODE=0 -DRVV_LMUL=$LMUL"
    make -C "$tree" app PROJECT=$APP TARGET=sim ARCH=rv32imczve32x_zicsr \
        COMPILER_FLAGS="$flags" >"$out/fw_build.log" 2>&1 || return 1
    cp "$tree/sw/build/main.hex" "$tree/sw/build/main.elf" "$out/"
}

run_sim() {   # run_sim <cfg> <job> <job_dir> <sim_binary>
    local cfg=$1 job=$2 dir=$3 bin=$4
    log "$cfg/$job: simulation started"
    local t0=$SECONDS rc
    (
        cd "$dir" || exit 1
        if [[ -n "$SIM_TIMEOUT" ]]; then
            timeout "$SIM_TIMEOUT" "$bin" +firmware="$dir/main.hex" >sim.log 2>&1
        else
            "$bin" +firmware="$dir/main.hex" >sim.log 2>&1
        fi
    )
    rc=$?
    local mins=$(( (SECONDS - t0) / 60 ))
    local verdict
    verdict="$(grep -aoE 'BENCH (PASSED|FAILED)' "$dir/uart0.log" 2>/dev/null | tail -1)"
    log "$cfg/$job: simulation finished, exit $rc, ${mins} min, ${verdict:-no summary (crashed or timed out)}"
}

run_config() {   # run_config <name> <vproc_config> <vreg_w> <vport_policy> <jobs...>
    local cfg=$1 vproc=$2 vreg=$3 vport=$4
    shift 4
    local jobs=("$@")
    local tree=$WORK_DIR/$cfg
    local out=$RESULTS_DIR/$cfg
    mkdir -p "$out"
    local params="VPROC_CONFIG=$vproc VREG_W=$vreg VPORT_POLICY=$vport"

    {
        echo "config:   $cfg"
        echo "params:   $params"
        echo "N=\"$N\" REPS=$REPS LMUL=$LMUL"
        echo "repo:     $(git -C "$REPO" rev-parse HEAD) + uncommitted changes (sha256 of diff: $(git -C "$REPO" diff HEAD | sha256sum | cut -c1-12))"
    } >"$out/config.txt"

    # 1. own copy of the repository (everything except build/ and results)
    log "$cfg: copying repository to $tree"
    mkdir -p "$tree"
    rsync -a --delete --exclude '/build/' --exclude '/seal_bench_results/' \
        --exclude '/fpga_results/' "$REPO/" "$tree/" || { log "$cfg: FAILED (rsync)"; return 1; }

    # 2. hardware + Verilator model
    log "$cfg: generating hardware and building the Verilator model ($params)"
    {
        make -C "$tree" mcu-gen CPU=cv32e40x MEMORY_BANKS=16 X_EXT=1 $params &&
        make -C "$tree" verilator-sim FUSESOC_PARAM="--X_EXT=1"
    } >"$out/hw_build.log" 2>&1
    local bin=$tree/$SIM_REL/Vtestharness
    if [[ ! -x "$bin" ]] || ! grep -q "VREG_W *= *$vreg;" "$tree/hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv"; then
        log "$cfg: FAILED hardware build, see $out/hw_build.log"
        return 1
    fi
    cp "$tree/hw/vendor/TU_Wien_vicuna/rtl/vproc_config.sv" "$out/"
    log "$cfg: Verilator model ready"

    # 3. firmware (sequential: one sw/build per tree), then simulations
    local pids=() job n name
    for n in $N; do
        for job in "${jobs[@]}"; do
            name=${job}_n$n
            mkdir -p "$out/$name"
            if ! build_firmware "$tree" "$job" "$n" "$out/$name"; then
                log "$cfg/$name: FAILED firmware build, see $out/$name/fw_build.log"
                continue
            fi
            run_in_slot run_sim "$cfg" "$name" "$out/$name" "$bin" &
            pids+=($!)
        done
    done
    wait "${pids[@]}" 2>/dev/null
    cat "$out"/*/uart0.log 2>/dev/null | grep -a '^RES,' >"$RESULTS_DIR/$cfg.log"
    log "$cfg: done"
}

make_report() {
    local logs=("$RESULTS_DIR"/*.log)
    [[ -e "${logs[0]}" ]] || { echo "no logs in $RESULTS_DIR"; return 1; }
    {
        echo "# SEAL_embedded_rvv: Verilator results"
        echo
        echo "Generated $(date '+%Y-%m-%d %H:%M') from \`$RESULTS_DIR\`."
        echo
        for f in "$RESULTS_DIR"/*/config.txt; do sed 's/^/    /' "$f"; echo; done
        python3 "$APP_DIR/scripts/bench_to_md.py" "${logs[@]}"
    } >"$RESULTS_DIR/REPORT.md"
    echo "report: $RESULTS_DIR/REPORT.md"
}

# -----------------------------------------------------------------------------
# Main
# -----------------------------------------------------------------------------
if [[ "${1:-}" == "--report-only" ]]; then
    RESULTS_DIR="${2:?usage: $0 --report-only <RESULTS_DIR>}"
    make_report
    exit $?
fi

mkdir -p "$RESULTS_DIR" "$WORK_DIR"
setup_env

wanted=("$@")
[[ ${#wanted[@]} -eq 0 ]] && wanted=(LOW MEDIUM HIGH)

log "SEAL_embedded_rvv benchmark: configs=${wanted[*]} N=\"$N\" REPS=$REPS LMUL=$LMUL JOBS=$JOBS"
log "results: $RESULTS_DIR"

cfg_pids=()
first=1
for name in "${wanted[@]}"; do
    line=""
    for c in "${CONFIGS[@]}"; do
        read -r cname vproc vreg vport <<<"$c"
        [[ "$cname" == "$name" ]] && line="$c"
    done
    [[ -z "$line" ]] && { log "unknown configuration $name (known: LOW MEDIUM HIGH)"; continue; }
    read -r cname vproc vreg vport <<<"$line"

    jobs=($BENCHES)
    if [[ $first -eq 1 && "$ENCODE_JOB" == "1" ]]; then jobs+=(encode); fi
    first=0

    run_config "$cname" "$vproc" "$vreg" "$vport" "${jobs[@]}" &
    cfg_pids+=($!)
done

wait "${cfg_pids[@]}"
make_report
log "all done"
