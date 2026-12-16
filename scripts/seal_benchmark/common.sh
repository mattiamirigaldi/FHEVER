#!/usr/bin/env bash
# =============================================================================
# Shared code of the SEAL-Embedded benchmark scripts (sourced, not run):
#   profile_vectorized_se_encryption.sh   vector (ANT-V) encryption + kernels
#   seal_embedded_profile.sh               scalar profile of the library (CVE2)
#
# Provides: environment setup, hardware configuration presets, work trees with
# their Verilator model, firmware builds, simulations limited to JOBS at a
# time (shared by every script running on the machine), logging.
# =============================================================================

SEAL_BENCH_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="$(git -C "$SEAL_BENCH_DIR" rev-parse --show-toplevel)"
APP=SEAL_embedded_rvv
APP_DIR=$REPO/sw/applications/$APP
SIM_REL=build/openhwgroup.org_systems_core-v-mini-mcu_0/sim-verilator

CONDA_ENV="${CONDA_ENV:-core-v-mini-mcu}"
RISCV="${RISCV:-$HOME/tools/riscv}"
VERILATOR="${VERILATOR:-/tools/verilator/4.210/bin}"
VERIBLE="${VERIBLE:-$HOME/software/verible/v0.0-3509-gc0a11ef3/bin}"
WORK_DIR="${WORK_DIR:-$REPO/build/seal_bench_work}"
JOBS="${JOBS:-$(( $(nproc) > 3 ? $(nproc) - 2 : 1 ))}"
SIM_TIMEOUT="${SIM_TIMEOUT:-}"

# -----------------------------------------------------------------------------
# Hardware configurations:
#   NAME  RV32VX  VLEN  DOUBLE_IF   (make mcu-gen RV32VX=.. VLEN=.. DOUBLE_IF=..)
#   CVE2                ANT-V with its vector extension off (RV32VX=0): the
#                       scalar cve2 core (CPU=cv32e20); VLEN is not used
#   SINGLE_IF_VLEN<W>   ANT-V (hw/vendor/edge_group_polito_antv): cve2 with its
#                       vector extension, VLEN = W bits per vector register.
#                       The 32 vector registers are mapped in SRAM (32 x VLEN/8
#                       bytes: 8 KiB / 16 KiB, in the 64 KiB `vrf` linker
#                       section) and accessed through the data port only.
#                       configs/seal_embedded.hjson: onetoM bus, 16 banks.
#   DOUBLE_IF_VLEN<W>   the same with ANT-V's double VRF interface: vector
#                       instructions also use the instruction port (even words
#                       of each vector register on the data port, odd words on
#                       the instruction port). configs/seal_embedded_double_if.hjson:
#                       NtoM bus, the vrf section in two interleaved banks.
#   VLEN2048, VLEN4096  former names of SINGLE_IF_VLEN2048 / _VLEN4096
# -----------------------------------------------------------------------------
CONFIGS=(
    "CVE2                0  2048  0"
    "SINGLE_IF_VLEN2048  1  2048  0"
    "SINGLE_IF_VLEN4096  1  4096  0"
    "DOUBLE_IF_VLEN2048  1  2048  1"
    "DOUBLE_IF_VLEN4096  1  4096  1"
    "VLEN2048            1  2048  0"
    "VLEN4096            1  4096  0"
)

# BENCH_SELECT mask of each job (see sw/applications/SEAL_embedded_rvv/bench_config.h)
declare -A SELECT=(
    [kernels]=BENCH_SEL_KERNELS
    [sym]=BENCH_SEL_ENCRYPT_SYM
    [asym]=BENCH_SEL_ENCRYPT_ASYM
    [encode]=BENCH_SEL_ENCODE
    [add_mod]=BENCH_SEL_POLY_ADD_MOD
    [neg_mod]=BENCH_SEL_POLY_NEG_MOD
    [mul_mod]=BENCH_SEL_POLY_MUL_MOD
    [mul_mod_shoup]=BENCH_SEL_POLY_MUL_SHOUP
    [ntt_shoup]=BENCH_SEL_NTT_SHOUP
    [ntt]=BENCH_SEL_NTT
    [ntt_ct]=BENCH_SEL_NTT_CT
    [ntt_fast]=BENCH_SEL_NTT_FAST
    [ntt_variants]=BENCH_SEL_NTT_VARIANTS
    [ntt_kl]=BENCH_SEL_NTTV_KL_V1
    [ntt_kl_reuse]=BENCH_SEL_NTTV_KL_REUSE
    [ntt_kl_lazy]=BENCH_SEL_NTTV_KL_LAZY
    [ntt_ct_fast]=BENCH_SEL_NTTV_CT
    [prof_encode]=BENCH_SEL_PROF_ENCODE
    [prof_sample_sym]=BENCH_SEL_PROF_SAMPLE_SYM
    [prof_sample_asym]=BENCH_SEL_PROF_SAMPLE_ASYM
)

# Prints "RV32VX VLEN DOUBLE_IF" of a preset, nothing if unknown.
config_params() {   # config_params <NAME>
    local c name rv32vx vlen dif
    for c in "${CONFIGS[@]}"; do
        read -r name rv32vx vlen dif <<<"$c"
        [[ "$name" == "$1" ]] && { echo "$rv32vx $vlen $dif"; return 0; }
    done
    return 1
}

# log <message>: timestamped line on stdout and in $STATUS_FILE
log() { echo "[$(date +%H:%M:%S)] $*" | tee -a "${STATUS_FILE:-/dev/null}"; }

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
# Simulation slots: at most JOBS simulations at once. The slot files live in
# WORK_DIR, so the limit holds across every script running on the machine
# (use the same JOBS in all of them).
# -----------------------------------------------------------------------------
run_in_slot() {   # run_in_slot <command...>
    local slot fd
    mkdir -p "$WORK_DIR/.slots"
    while true; do
        for ((slot = 0; slot < JOBS; slot++)); do
            exec {fd}>"$WORK_DIR/.slots/$slot"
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

# with_tree_lock <tree> <command...>: one script at a time may sync, generate
# or build firmware in a work tree (simulations do not need the lock).
with_tree_lock() {
    local tree=$1 fd rc
    shift
    mkdir -p "$(dirname "$tree")"
    exec {fd}>"$tree.lock"
    flock "$fd"
    "$@"
    rc=$?
    flock -u "$fd"
    exec {fd}>&-
    return $rc
}

# BENCH_SELECT value of a job, as a plain number ("a+b" joins several
# benchmarks). The BENCH_SEL_* names are expanded with the C preprocessor from
# bench_config.h, so no shell metacharacters reach the build.
select_of() {   # select_of <job>
    local job=$1 part expr="" val
    for part in ${job//+/ }; do
        [[ -n "${SELECT[$part]:-}" ]] || { echo "unknown benchmark '$part'" >&2; return 1; }
        expr+="${expr:+|}${SELECT[$part]}"
    done
    val=$(printf '#include "bench_config.h"\n(%s)\n' "$expr" |
          riscv32-unknown-elf-gcc -E -P -x c -I "$APP_DIR" - | tr -d 'u \n')
    echo $(( val ))
}

# -----------------------------------------------------------------------------
# Work tree of one hardware configuration: copy of the repository (mcu-gen
# rewrites generated files, so configurations cannot share one tree),
# hardware generated for it, Verilator model.
#   prepare_tree <tree> <rv32vx> <vlen> <hw_log> <rebuild: 0|1> [<double_if: 0|1>]
# The sources are always synced and mcu-gen always runs (it also writes the
# linker script, from configs/seal_embedded.hjson, or with double_if = 1 from
# configs/seal_embedded_double_if.hjson). The Verilator model is rebuilt if
# <rebuild> is 1, if it is missing, or if it was built for another
# configuration. Call it inside with_tree_lock.
# -----------------------------------------------------------------------------
prepare_tree() {
    local tree=$1 rv32vx=$2 vlen=$3 hwlog=$4 rebuild=$5 dif=${6:-0}
    local params="RV32VX=$rv32vx VLEN=$vlen DOUBLE_IF=$dif"
    # the double-interface config sets its own banks (14 + 2 interleaved):
    # MEMORY_BANKS would override them
    local banks="MEMORY_BANKS=16"
    [[ "$dif" == 1 ]] && banks=""
    local bin=$tree/$SIM_REL/Vtestharness stamp=$tree/build/.seal_hw_params
    mkdir -p "$tree"
    rsync -a --delete --exclude '/build/' --exclude '/seal_bench_results/' \
        --exclude '/fpga_results/' --exclude '/scripts/seal_benchmark/output/' \
        "$REPO/" "$tree/" || return 1
    if [[ "$rebuild" != 1 && -x "$bin" && "$(cat "$stamp" 2>/dev/null)" == "$params" ]]; then
        make -C "$tree" mcu-gen CPU=cv32e20 $banks $params >"$hwlog" 2>&1 || return 1
        echo "Verilator model reused ($params)" >>"$hwlog"
    else
        {
            make -C "$tree" mcu-gen CPU=cv32e20 $banks $params &&
            make -C "$tree" verilator-sim DOUBLE_IF=$dif
        } >"$hwlog" 2>&1 || return 1
        [[ -x "$bin" ]] || return 1
        echo "$params" >"$stamp"
    fi
    # the generated package must carry the requested configuration
    local pkg=$tree/hw/core-v-mini-mcu/include/core_v_mini_mcu_pkg.sv
    grep -q "VLEN *= *$vlen;" "$pkg" && grep -q "RV32VX *= *1'b$rv32vx;" "$pkg" || return 1
    if [[ "$dif" == 1 ]]; then
        grep -q "BusType *= *NtoM;" "$pkg"
    else
        grep -q "BusType *= *onetoM;" "$pkg"
    fi
}

# build_firmware <tree> <out_dir> <compiler flags> [SE_PARAMS_N]
# Builds sw/applications/SEAL_embedded_rvv in <tree> and copies main.hex/.elf
# to <out_dir>. SE_PARAMS_N selects sw/SEAL_embedded/params/n<N> (the
# library's precomputed tables, used by its "load" settings). Call it inside
# with_tree_lock.
build_firmware() {
    local tree=$1 out=$2 flags=$3 pn=${4:-4096}
    SE_PARAMS_N=$pn make -C "$tree" app PROJECT=$APP TARGET=sim ARCH=rv32imczve32x_zicsr \
        COMPILER_FLAGS="$flags" >"$out/fw_build.log" 2>&1 || return 1
    cp "$tree/sw/build/main.hex" "$tree/sw/build/main.elf" "$out/"
}

# run_sim <label> <job_dir> <sim_binary>: runs main.hex of <job_dir> there
# (uart0.log, sim.log).
run_sim() {
    local label=$1 dir=$2 bin=$3
    log "$label: simulation started"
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
    log "$label: simulation finished, exit $rc, ${mins} min, ${verdict:-no summary (crashed or timed out)}"
}

# Copy of the simulator binary for one script run: a later hardware rebuild
# in the same tree then cannot replace it under running simulations.
snapshot_sim() {   # snapshot_sim <tree> <dest_dir> -> prints the copy's path
    local src=$1/$SIM_REL/Vtestharness
    mkdir -p "$2"
    cp "$src" "$2/Vtestharness" && echo "$2/Vtestharness"
}
