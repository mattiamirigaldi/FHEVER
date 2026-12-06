#!/usr/bin/env python3
"""Build REPORT.md, results.json and results.csv from an ASIC evaluation run.

Usage: make_report.py <RESULTS_DIR>

<RESULTS_DIR>/<CFG>/meta.json                written by run_asic_eval.sh
<RESULTS_DIR>/<CFG>/core_v_mini_mcu_pkg.sv   generated package actually built (CpuType, RV32VX, VLEN)
<RESULTS_DIR>/<CFG>/T<period>/               DC reports of one compile:
    qor.rpt area.rpt power.rpt clock_gating.rpt clocks.rpt timing_*.rpt
    synth.log make.log metrics_dc.txt status
All numbers are read from these files; nothing is estimated except the
quantities explicitly marked as derived (T_min, f_max, overheads, GE).
"""
import csv
import json
import os
import re
import sys

ORDER = ["CVE2", "VLEN2048", "VLEN4096"]
BASE = "CVE2"                                     # scalar baseline; the others are ANT-V
REF_PERIOD = os.environ.get("REF_PERIOD", "14")   # common to all configurations; override with REF_PERIOD=13
CPU = "cpu_subsystem_i"                           # contains the CVE2 / ANT-V core (incl. ANT-V's vector logic)
SUBSYSTEMS = [CPU, "memory_subsystem_i", "peripheral_subsystem_i",
              "ao_peripheral_subsystem_i", "debug_subsystem_i", "system_bus_i"]
# RTL modules ANT-V adds to (or substitutes in) the CVE2 core (its cve2_vector.core).
# Found in the hierarchy by design name, whatever their instance path.
ANTV_MODULES = ["cve2_vrf_interface", "cve2_agu", "cve2_lsu_interface", "cve2_dmem_switch",
                "cve2_cs_registers_vec", "cve2_multdiv_fast_fracturable", "cve2_fracturable_adder"]
CPU_DEPTH = 3                                     # CPU breakdown: levels below cpu_subsystem_i


# ----------------------------------------------------------------------------- parsers
def read(path):
    try:
        with open(path, errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def num(s):
    try:
        return float(s)
    except (TypeError, ValueError):
        return None


def parse_metrics(txt):
    d = {}
    for line in txt.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def parse_qor(txt):
    q = {"groups": {}}
    for m in re.finditer(r"Timing Path Group '(\w+)'(.*?)(?=Timing Path Group|Cell Count|\Z)", txt, re.S):
        body = m.group(2)
        g = {}
        for key, name in [("Critical Path Length", "crit_len"), ("Critical Path Slack", "wns"),
                          ("Critical Path Clk Period", "period"), ("Total Negative Slack", "tns"),
                          ("No. of Violating Paths", "nvp"), ("Worst Hold Violation", "whv"),
                          ("Total Hold Violation", "thv"), ("No. of Hold Violations", "nhv"),
                          ("Levels of Logic", "levels")]:
            mm = re.search(re.escape(key) + r":\s*(-?[\d.]+)", body)
            if mm:
                g[name] = float(mm.group(1))
        q["groups"][m.group(1)] = g
    for key, name in [("Leaf Cell Count", "leaf_cells"), ("Buf/Inv Cell Count", "bufinv_cells"),
                      ("Combinational Cell Count", "comb_cells"), ("Sequential Cell Count", "seq_cells"),
                      ("Macro Count", "macro_count"), ("Combinational Area", "comb_area"),
                      ("Noncombinational Area", "noncomb_area"), ("Buf/Inv Area", "bufinv_area"),
                      ("Macro/Black Box Area", "macro_area"), ("Cell Area", "cell_area"),
                      ("Design Area", "design_area"), ("Max Trans Violations", "max_trans_viol"),
                      ("Max Cap Violations", "max_cap_viol")]:
        mm = re.search(re.escape(key) + r":\s*(-?[\d.]+)", txt)
        if mm:
            q[name] = float(mm.group(1))
    return q


def parse_area(txt):
    """report_area -hier -nosplit -> {instance path: {total, comb, noncomb, bbox}}"""
    rows = {}
    for line in txt.splitlines():
        f = line.split()
        if len(f) >= 7 and all(num(x) is not None for x in f[1:6]):
            rows[f[0]] = {"total": float(f[1]), "pct": float(f[2]), "comb": float(f[3]),
                          "noncomb": float(f[4]), "bbox": float(f[5]), "design": f[6]}
    return rows


def parse_power(txt):
    p = {}
    m = re.search(r"Leakage Power Units = 1(\w+)", txt)
    p["leak_unit"] = m.group(1) if m else "?"
    m = re.search(r"Dynamic Power Units = 1(\w+)", txt)
    p["dyn_unit"] = m.group(1) if m else "?"
    m = re.search(r"Operating Conditions: (\S+)\s+Library: (\S+)", txt)
    if m:
        p["op_cond"], p["op_lib"] = m.group(1), m.group(2)
    m = re.search(r"Global Operating Voltage = ([\d.]+)", txt)
    p["voltage"] = num(m.group(1)) if m else None
    scale = {"pW": 1e-9, "nW": 1e-6, "uW": 1e-3, "mW": 1.0, "W": 1e3}
    ls = scale.get(p["leak_unit"], None)
    # hierarchical rows: "<inst> (<design>)" then "switch int leak total %" (same or next line)
    lines = txt.splitlines()
    for i, line in enumerate(lines):
        f = line.split()
        if not f:
            continue
        name = f[0]
        vals = [x for x in f[1:] if num(x) is not None]
        if len(vals) < 5 and i + 1 < len(lines):
            vals = [x for x in lines[i + 1].split() if num(x) is not None]
        if len(vals) >= 5 and (name in SUBSYSTEMS or name == "core_v_mini_mcu") and name not in p:
            sw, it, lk, tot = (float(v) for v in vals[:4])
            p[name] = {"switch_mW": sw, "int_mW": it,
                       "leak_mW": lk * ls if ls else None, "total_mW": tot}
    return p


def parse_clock_gating(txt):
    d = {}
    for key, name in [("Number of Gated registers", "gated"), ("Number of Ungated registers", "ungated"),
                      ("Total number of registers", "regs"), ("Number of Clock gating elements", "cg_elements")]:
        m = re.search(re.escape(key) + r"\s*\|\s*(\d+)", txt)
        if m:
            d[name] = int(m.group(1))
    return d


def parse_log(txt, make_txt):
    d = {"errors": len(re.findall(r"^Error", txt, re.M)),
         "unresolved": len(re.findall(r"\(LINK-5\)", txt)),
         "done": "=== synthesis done" in txt}
    m = re.findall(r"Elapsed time for this session (\d+) seconds", txt)
    d["elapsed_s"] = int(m[-1]) if m else None
    m = re.findall(r"Memory usage for this session including child processes (\d+) Mbytes", txt)
    d["mem_MB"] = int(m[-1]) if m else None
    m = re.search(r"Maximum resident set size \(kbytes\): (\d+)", make_txt)
    d["max_rss_MB"] = int(m.group(1)) // 1024 if m else None
    m = re.search(r"Version: (\S+)", txt)
    d["version"] = m.group(1) if m else None
    return d


def parse_pkg(txt):
    """Configuration localparams of the generated core_v_mini_mcu_pkg.sv."""
    d = {}
    for k in ["CpuType", "RV32VX", "VLEN", "MEM_SIZE", "NUM_BANKS"]:
        m = re.search(r"localparam\s+[^=;]*\b" + k + r"\s*=\s*([^;]+);", txt)
        if m:
            d[k] = m.group(1).strip()
    return d


def antv_module(design):
    """ANT-V module of a DC design name (possibly parameterized/uniquified), else None."""
    for m in ANTV_MODULES:
        if design == m or design.startswith(m + "_"):
            return m
    return None


def short_design(design):
    """Module name without DC's parameter / uniquify suffixes (display only)."""
    return antv_module(design) or re.sub(r"_\d+$", "", re.sub(r"_[A-Z].*$", "", design))


# ----------------------------------------------------------------------------- collection
def collect(rd):
    res = {}
    for cfg in ORDER:
        cdir = os.path.join(rd, cfg)
        if not os.path.isdir(cdir):
            continue
        meta = json.loads(read(os.path.join(cdir, "meta.json")) or "{}")
        c = {"meta": meta, "pkg": parse_pkg(read(os.path.join(cdir, "core_v_mini_mcu_pkg.sv"))),
             "runs": {}}
        periods = meta.get("periods_ns") or sorted(
            [d[1:] for d in os.listdir(cdir) if d.startswith("T")], key=float, reverse=True)
        for T in periods:
            td = os.path.join(cdir, "T" + T)
            if not os.path.isdir(td):
                continue
            r = {"status": read(os.path.join(td, "status")).strip() or "MISSING"}
            r["metrics"] = parse_metrics(read(os.path.join(td, "metrics_dc.txt")))
            r["qor"] = parse_qor(read(os.path.join(td, "qor.rpt")))
            r["area"] = parse_area(read(os.path.join(td, "area.rpt")))
            r["power"] = parse_power(read(os.path.join(td, "power.rpt")))
            r["cg"] = parse_clock_gating(read(os.path.join(td, "clock_gating.rpt")))
            r["log"] = parse_log(read(os.path.join(td, "synth.log")), read(os.path.join(td, "make.log")))
            derive(r, float(T))
            c["runs"][T] = r
        res[cfg] = c
    return res


def derive(r, T):
    a, q, m = r["area"], r["qor"], r["metrics"]
    top = a.get("core_v_mini_mcu", {})
    d = {}
    d["total"] = top.get("total", q.get("design_area"))
    d["macro"] = q.get("macro_area")
    d["stdcell"] = (q.get("comb_area") or 0) + (q.get("noncomb_area") or 0) if q.get("comb_area") is not None else None
    for s in SUBSYSTEMS:
        d[s] = a.get(s, {}).get("total")
    d["top_glue"] = top.get("comb", 0) + top.get("noncomb", 0) if top else None
    # CPU subsystem hierarchy (paths relative to cpu_subsystem_i): blocks down to
    # CPU_DEPTH levels, plus every instance of an ANT-V module at any depth
    inside = {k[len(CPU) + 1:]: v for k, v in a.items() if k.startswith(CPU + "/")}
    d["cpu_children"] = {k: {"total": v["total"], "design": v["design"], "antv": antv_module(v["design"])}
                         for k, v in inside.items()
                         if k.count("/") < CPU_DEPTH or antv_module(v["design"])}
    # ANT-V vector blocks: area per module (all its instances) and total of the
    # outermost instances (a block nested in another ANT-V block is counted once)
    antv = {k: v for k, v in inside.items() if antv_module(v["design"])}
    d["antv_blocks"] = {}
    for k, v in antv.items():
        mod = antv_module(v["design"])
        d["antv_blocks"][mod] = d["antv_blocks"].get(mod, 0) + v["total"]
    outer = [v["total"] for k, v in antv.items() if not any(k.startswith(o + "/") for o in antv)]
    d["antv_total"] = sum(outer) if outer else None
    nand = [num(v) for k, v in m.items() if k.startswith("nand2_area.")]
    nand = [x for x in nand if x]
    d["nand2_area"] = nand[0] if nand else None
    cpu = d.get(CPU)
    if cpu and d["total"]:
        d["cpu_pct_total"] = 100 * cpu / d["total"]
        if d["stdcell"]:
            d["cpu_pct_logic"] = 100 * cpu / d["stdcell"]
    wns = num(m.get("setup.SYSTEM_CLK.slack"))
    if wns is None:
        wns = q.get("groups", {}).get("SYSTEM_CLK", {}).get("wns")
    d["wns"] = wns
    if wns is not None:
        d["t_min"] = T - wns
        d["f_max"] = 1000.0 / d["t_min"] if d["t_min"] > 0 else None
        d["met"] = wns >= 0
    r["d"] = d


# ----------------------------------------------------------------------------- formatting
def f0(x):
    return "–" if x is None else f"{x:,.0f}"


def f1(x):
    return "–" if x is None else f"{x:,.1f}"


def f2(x):
    return "–" if x is None else f"{x:,.2f}"


def f3(x):
    return "–" if x is None else f"{x:,.3f}"


def mm2(x):
    return "–" if x is None else f"{x / 1e6:,.4f}"


def kge(x, nand):
    return "–" if (x is None or not nand) else f"{x / nand / 1000:,.1f}"


def ok_runs(c):
    return {T: r for T, r in c["runs"].items() if r["status"] == "OK"}


def ref_run(c):
    runs = ok_runs(c)
    if REF_PERIOD in runs:
        return REF_PERIOD, runs[REF_PERIOD]
    if runs:
        T = sorted(runs, key=float)[0]
        return T, runs[T]
    return None, None


def base_run(res, T):
    """CVE2 run an ANT-V run at period T is compared with: the CVE2 run at the
    same period if it compiled, else the CVE2 reference run."""
    if BASE not in res:
        return None, None
    runs = ok_runs(res[BASE])
    if T in runs:
        return T, runs[T]
    return ref_run(res[BASE])


def overhead(d, b):
    """Area differences (derived) of run d with respect to the CVE2 baseline run b."""
    o = {}
    for k, name in [("total", "soc"), ("stdcell", "logic"), (CPU, "cpu")]:
        x, y = d.get(k), b.get(k)
        if x is not None and y:
            o[f"d_{name}"] = x - y
            o[f"d_{name}_pct"] = 100 * (x / y - 1)
            o[f"{name}_ratio"] = x / y
    return o


def rv32vx(c):
    """True if the configuration has ANT-V's vector extension enabled."""
    p = c["pkg"].get("RV32VX")
    if p is not None:
        return p.endswith("1")
    return c["meta"].get("params", {}).get("RV32VX") == "1"


def pct_s(x, sign=False):
    return "–" if x is None else (f"{x:+.1f}%" if sign else f"{x:.1f}%")


# ----------------------------------------------------------------------------- report
def report(rd, res):
    L = []
    w = L.append
    any_run = next((r for c in res.values() for r in c["runs"].values() if r["status"] == "OK"), None)
    m0 = any_run["metrics"] if any_run else {}
    p0 = any_run["power"] if any_run else {}
    nand = any_run["d"]["nand2_area"] if any_run else None
    dc_ver = (any_run["log"]["version"] if any_run else None) or read(os.path.join(rd, "dc_version.txt")).strip()
    vec = [c for c in res if c != BASE]

    w(f"# ASIC synthesis results: X-HEEP + CVE2 and X-HEEP + ANT-V ({' / '.join(o for o in ORDER if o != BASE)})")
    w("")
    w(f"Results folder: `{rd}`. Generated by `scripts/asic_eval/make_report.py` from the Design Compiler "
      "reports in this folder. All numbers are read from the tool reports; derived quantities are marked as such. "
      "Machine-readable copies: `results.json`, `results.csv`.")
    w("")

    # ---- status
    w("## 1. Run status")
    w("")
    w("| Config | Result | Clock periods (ns) | Compiles OK | Source revision | Duration (min) | Notes |")
    w("|---|---|---|---|---|---|---|")
    for cfg, c in res.items():
        mt = c["meta"]
        runs = c["runs"]
        okn = sum(1 for r in runs.values() if r["status"] == "OK")
        rev = f"`{mt.get('git_rev', '?')}`" + (" + uncommitted changes (diff sha256 `%s`)" % mt.get("git_diff_sha256", "")[:12]
                                               if mt.get("git_dirty") == "1" else " (exact commit)")
        w(f"| {cfg} | {mt.get('status', '?')} | {', '.join(mt.get('periods_ns', []))} | {okn}/{len(mt.get('periods_ns', []))} "
          f"| {rev} | {mt.get('duration_min', '?')} | {mt.get('note', '')} |")
    w("")

    # ---- methodology
    w("## 2. Methodology")
    w("")
    w(f"- **Tool:** Synopsys Design Compiler `{dc_ver}` (`dc_shell-t`, `compile_ultra`), driven by FuseSoC "
      "(`asic_synthesis` target, edalize `design_compiler` backend).")
    w(f"- **Technology:** TSMC 65 nm LP. Target libraries (mapping): `{m0.get('target_library', '?')}` "
      "(SVT + LVT standard cells, worst-case corner).")
    w(f"- **Operating condition used for timing/power:** `{p0.get('op_cond', '?')}` of `{p0.get('op_lib', '?')}`, "
      f"{p0.get('voltage', '?')} V.")
    w("- **SRAM:** 16 banks × 32 KiB = 512 KiB, each a `TS1N65LPLL8192X32M16` macro (8192 × 32 bit), "
      "`ss1p08v125c` corner. Macros are black boxes: their area is the library area; they are not synthesized.")
    w("- **Top level:** `core_v_mini_mcu` (no pad ring). The CPU is CVE2 (`cv32e20`, `cve2_top` instance "
      f"`{CPU}/gen_cv32e20.cv32e20_i`). For the ANT-V configurations the vector extension is part of that CPU "
      "instance and its vector register file is mapped in the SoC SRAM, so there is no separate vector unit and no "
      "dedicated register-file logic. `X_EXT=0` (coprocessor interface unused) in all configurations.")
    w("- **Elaboration:** once per configuration (`elaborate core_v_mini_mcu -parameters X_EXT=0,COREV_PULP=0,FPU=0`); "
      "the elaborated design (`precompiled.ddc`) is then compiled once per clock period. Before elaboration the "
      "generated `core_v_mini_mcu_pkg.sv` is checked for the requested `CpuType`, `RV32VX` and `VLEN`. Each elaboration "
      "is checked for zero `Error` messages, zero unresolved references (LINK-5) and the presence of `cve2_*` modules; "
      "for `RV32VX=1` the presence of ANT-V's `cve2_vrf_interface` is reported (informative check).")
    w(f"- **Compile:** `compile_ultra -no_autoungroup -no_boundary_optimization -timing -gate_clock` "
      f"(DIAG_MODE={m0.get('diag_mode', '?')}): hierarchy preserved so that the CPU subsystem and its sub-blocks can be "
      "measured separately; no retiming, no boundary optimization across subsystems. Clock gating inserted with "
      "integrated clock-gating cells (`CKLNQD16LVT`, min. 3 bits per gate).")
    w("- **Constraints:** single system clock `SYSTEM_CLK` on `clk_i` with the period of each run; clock uncertainty 0; "
      "input and output delays 0 on all I/O (relative to `SYSTEM_CLK`); `rst_ni` false path; `i2s_sck_o` false path "
      "(the I2S serial clock is derived from `clk_i` and drives an output port). `JTAG_CLK` (`jtag_tck_i`) and "
      "`SPI_SLAVE_CLK` (`spi_slave_sck_i`), 100 ns each, asynchronous to `SYSTEM_CLK`. Ideal clocks (no clock tree), "
      "zero wire-load model (no net parasitics).")
    w("- **Area unit:** µm² (library area unit) unless stated otherwise. "
      + (f"Gate equivalents (GE) use the area of `ND2D1` = {nand:.4f} µm² read from the target library "
         "(derived quantity)." if nand else "GE not computed (ND2D1 area not found)."))
    w("- **T_min and f_max (derived):** T_min = T − WNS(SYSTEM_CLK), f_max = 1/T_min, from the run at period T. "
      "They are estimates from a single synthesis run; the design is only *timing-clean* at a period where WNS ≥ 0.")
    w(f"- **ANT-V overhead (derived):** ΔA = A(ANT-V) − A(CVE2) for the whole SoC, the standard-cell logic and the CPU "
      f"subsystem (`{CPU}`), and the ratio A_CPU(ANT-V) / A_CPU(CVE2). The CVE2 run used is the one at the same "
      "clock period if it compiled, otherwise the CVE2 reference run (periods shown in §7).")
    w(f"- **ANT-V vector blocks (derived):** instances inside `{CPU}` whose design is one of the modules ANT-V adds "
      "to the CVE2 core (" + ", ".join(f"`{m}`" for m in ANTV_MODULES) + "), found by design name; the total counts "
      "only outermost instances. Some of these modules may take over the function of scalar CVE2 modules "
      "(e.g. the fracturable multiplier/divider), so their area is not all vector overhead: the overhead is ΔA_CPU.")
    w("")

    # ---- configurations
    w("## 3. Configurations")
    w("")
    w("| Config | Description | CPU (`CpuType`) | `RV32VX` | VLEN (bits) | Vector register file | `make mcu-gen` parameters | Clock periods (ns) |")
    w("|---|---|---|---|---|---|---|---|")
    for cfg, c in res.items():
        mt, pk = c["meta"], c["pkg"]
        prm = mt.get("params", {})
        rv = rv32vx(c)
        vlen = pk.get("VLEN", prm.get("VLEN", "?")) if rv else "– (unused)"
        vrf = (f"32 × {vlen} bit = {32 * int(vlen) / 8 / 1024:g} KiB in SoC SRAM (`vrf` section)"
               if rv and str(vlen).isdigit() else "–")
        w(f"| {cfg} | {mt.get('description', '')} | `{pk.get('CpuType', prm.get('CPU', '?'))}` "
          f"| `{pk.get('RV32VX', prm.get('RV32VX', '?'))}` | {vlen} | {vrf} "
          f"| `{' '.join(f'{k}={v}' for k, v in prm.items())}` | {', '.join(mt.get('periods_ns', []))} |")
    w("")
    w("All configurations use the CVE2 core with `MEMORY_BANKS=16` and `X_EXT=0`. ANT-V (`RV32VX=1`) adds a subset "
      "of the RISC-V vector extension to the CVE2 pipeline; its 32 vector registers are memory-mapped in the SoC SRAM "
      "(`vrf` linker section, 64 KiB at `0x70000`, `configs/seal_embedded.hjson`), so the SRAM macros are the same "
      "in all configurations. CPU, `RV32VX` and VLEN are read from the generated `core_v_mini_mcu_pkg.sv` of each run.")
    w("")

    # ---- area at reference period
    w(f"## 4. Area (reference clock period {REF_PERIOD} ns)")
    w("")
    hdr = ("| Config | Period (ns) | Total area (mm²) | SRAM macros (mm²) | Std-cell logic (mm²) | CPU subsystem (mm²) "
           "| ANT-V vector blocks (mm²) | CPU subsystem % of total | CPU subsystem % of logic | Logic (kGE) "
           "| CPU subsystem (kGE) | ANT-V vector blocks (kGE) |")
    w(hdr)
    w("|---" * (hdr.count("|") - 1) + "|")
    for cfg, c in res.items():
        T, r = ref_run(c)
        if not r:
            w(f"| {cfg} | – | (no successful compile) |" + "|" * 9)
            continue
        d = r["d"]
        w(f"| {cfg} | {T} | {mm2(d['total'])} | {mm2(d['macro'])} | {mm2(d['stdcell'])} | {mm2(d.get(CPU))} "
          f"| {mm2(d.get('antv_total'))} | {pct_s(d.get('cpu_pct_total'))} | {pct_s(d.get('cpu_pct_logic'))} "
          f"| {kge(d['stdcell'], d['nand2_area'])} | {kge(d.get(CPU), d['nand2_area'])} "
          f"| {kge(d.get('antv_total'), d['nand2_area'])} |")
    w("")
    w("Area breakdown by subsystem (µm², reference period):")
    w("")
    w("| Config | " + " | ".join(f"`{s}`" for s in SUBSYSTEMS) + " | top-level glue | Total |")
    w("|---|" + "---|" * (len(SUBSYSTEMS) + 2))
    for cfg, c in res.items():
        T, r = ref_run(c)
        if r:
            d = r["d"]
            w(f"| {cfg} | " + " | ".join(f0(d.get(s)) for s in SUBSYSTEMS) + f" | {f0(d.get('top_glue'))} | {f0(d['total'])} |")
    w("")
    w("Cell statistics (reference period, from `report_qor`):")
    w("")
    w("| Config | Leaf cells | Combinational | Sequential | Buf/Inv | Macros | Comb. area (µm²) | Non-comb. area (µm²) | Flip-flops | Latches | Gated registers |")
    w("|---|---|---|---|---|---|---|---|---|---|---|")
    for cfg, c in res.items():
        T, r = ref_run(c)
        if r:
            q, m, cg = r["qor"], r["metrics"], r["cg"]
            gated = f"{cg['gated']:,} / {cg['regs']:,}" if cg.get("regs") else "–"
            w(f"| {cfg} | {f0(q.get('leaf_cells'))} | {f0(q.get('comb_cells'))} | {f0(q.get('seq_cells'))} "
              f"| {f0(q.get('bufinv_cells'))} | {f0(q.get('macro_count'))} | {f0(q.get('comb_area'))} "
              f"| {f0(q.get('noncomb_area'))} | {m.get('n_flipflops', '–')} | {m.get('n_latches', '–')} | {gated} |")
    w("")
    w("`Macros` counts library cells marked as macros; the SRAMs appear in *SRAM macros* (black-box area) regardless.")
    w("")

    # ---- timing
    w("## 5. Timing (setup, `SYSTEM_CLK`)")
    w("")
    w("| Config | Period T (ns) | Status | WNS (ns) | TNS (ns) | Violating paths | Met? | T_min (ns, derived) | f_max (MHz, derived) | Logic levels | Hold WNS (ns, pre-CTS) | Total area (mm²) |")
    w("|---|---|---|---|---|---|---|---|---|---|---|---|")
    for cfg, c in res.items():
        for T in sorted(c["runs"], key=float, reverse=True):
            r = c["runs"][T]
            if r["status"] != "OK":
                w(f"| {cfg} | {T} | {r['status']} | | | | | | | | | |")
                continue
            g = r["qor"]["groups"].get("SYSTEM_CLK", {})
            d, m = r["d"], r["metrics"]
            w(f"| {cfg} | {T} | OK | {f3(d['wns'])} | {f2(g.get('tns'))} | {f0(g.get('nvp'))} "
              f"| {'yes' if d.get('met') else 'no'} | {f3(d.get('t_min'))} | {f1(d.get('f_max'))} "
              f"| {m.get('setup.SYSTEM_CLK.logic_levels', '–')} | {m.get('hold.SYSTEM_CLK.slack', '–')} | {mm2(d['total'])} |")
    w("")
    w("Best timing-clean point per configuration (smallest period with WNS ≥ 0 among the periods tried):")
    w("")
    w("| Config | Smallest met period (ns) | Area there (mm²) | CPU subsystem there (mm²) | Best f_max estimate over all runs (MHz) |")
    w("|---|---|---|---|---|")
    for cfg, c in res.items():
        runs = ok_runs(c)
        met = sorted([T for T, r in runs.items() if r["d"].get("met")], key=float)
        fbest = max([r["d"]["f_max"] for r in runs.values() if r["d"].get("f_max")], default=None)
        if met:
            r = runs[met[0]]
            w(f"| {cfg} | {met[0]} | {mm2(r['d']['total'])} | {mm2(r['d'].get(CPU))} | {f1(fbest)} |")
        else:
            w(f"| {cfg} | none of {', '.join(c['meta'].get('periods_ns', []))} | – | – | {f1(fbest)} |")
    w("")
    w("Critical path (worst setup path of `SYSTEM_CLK`) per run:")
    w("")
    w("| Config | T (ns) | Startpoint | Endpoint | Subsystems crossed |")
    w("|---|---|---|---|---|")
    for cfg, c in res.items():
        for T in sorted(ok_runs(c), key=float, reverse=True):
            m = c["runs"][T]["metrics"]
            w(f"| {cfg} | {T} | `{m.get('setup.SYSTEM_CLK.startpoint', '?')}` | `{m.get('setup.SYSTEM_CLK.endpoint', '?')}` "
              f"| {m.get('setup.SYSTEM_CLK.blocks', '?')} |")
    w("")
    w("Other clock groups (reference period): ")
    w("")
    for cfg, c in res.items():
        T, r = ref_run(c)
        if r:
            m = r["metrics"]
            w(f"- {cfg}: JTAG_CLK WNS {m.get('setup.JTAG_CLK.slack', '–')} ns, "
              f"SPI_SLAVE_CLK WNS {m.get('setup.SPI_SLAVE_CLK.slack', '–')} ns (100 ns period).")
    w("")

    # ---- CPU subsystem internals
    cfgs_ok = [cfg for cfg in res if ref_run(res[cfg])[1]]
    if cfgs_ok:
        w(f"## 6. CPU subsystem and ANT-V vector blocks (reference period {REF_PERIOD} ns, µm²)")
        w("")
        w(f"ANT-V vector blocks inside `{CPU}`, per module (all instances; % of the CPU subsystem):")
        w("")
        w("| ANT-V module | " + " | ".join(cfgs_ok) + " |")
        w("|---|" + "---|" * len(cfgs_ok))

        def cell(v, tot):
            return "–" if v is None else f"{v:,.0f} ({100 * v / tot:.1f}%)" if tot else f0(v)

        for mod in ANTV_MODULES:
            cells = []
            for cfg in cfgs_ok:
                d = ref_run(res[cfg])[1]["d"]
                cells.append(cell(d["antv_blocks"].get(mod), d.get(CPU)))
            w(f"| `{mod}` | " + " | ".join(cells) + " |")
        cells, rest = [], []
        for cfg in cfgs_ok:
            d = ref_run(res[cfg])[1]["d"]
            cells.append(cell(d.get("antv_total"), d.get(CPU)))
            cpu = d.get(CPU)
            rest.append(cell(cpu - (d.get("antv_total") or 0), cpu) if cpu else "–")
        w("| **ANT-V vector blocks total** (outermost instances) | " + " | ".join(cells) + " |")
        w("| rest of the CPU subsystem (scalar core, glue) | " + " | ".join(rest) + " |")
        w(f"| **`{CPU}` total** | " + " | ".join(f0(ref_run(res[c])[1]["d"].get(CPU)) for c in cfgs_ok) + " |")
        w("")
        w("A module nested inside another ANT-V module is also included in its parent's row, so the module rows need "
          "not add up to the total. Blocks ANT-V modifies in place (not separate modules) are in the next table only.")
        w("")

        def big_children(cfg):
            d = ref_run(res[cfg])[1]["d"]
            tot = d.get(CPU)
            if not tot:
                return {}
            return {k: v for k, v in d["cpu_children"].items()
                    if not k.split("/")[-1].startswith("clk_gate_") and (v["antv"] or v["total"] >= 0.005 * tot)}

        names = sorted({k for c in cfgs_ok for k in big_children(c)})
        if names:
            w(f"CPU subsystem breakdown by instance (paths relative to `{CPU}`, down to {CPU_DEPTH} levels, blocks "
              "with at least 0.5% of the CPU subsystem; ANT-V modules at any depth, marked *ANT-V*):")
            w("")
            w("| Instance | Module | " + " | ".join(cfgs_ok) + " |")
            w("|---|---|" + "---|" * len(cfgs_ok))
            for n in names:
                mods, cells = set(), []
                for cfg in cfgs_ok:
                    d = ref_run(res[cfg])[1]["d"]
                    v = d["cpu_children"].get(n)
                    if v:
                        mods.add(short_design(v["design"]) + (" (*ANT-V*)" if v["antv"] else ""))
                    cells.append(cell(v["total"] if v else None, d.get(CPU)))
                w(f"| `{n}` | {', '.join(sorted(mods))} | " + " | ".join(cells) + " |")
            w("")

    # ---- comparison with the CVE2 baseline
    if BASE in res and vec:
        w(f"## 7. ANT-V overhead vs. CVE2 baseline (reference period {REF_PERIOD} ns)")
        w("")
        w("| Config | Periods (ns): config / CVE2 | Total area (mm²) | ΔA_SoC (mm²) | ΔA_SoC / A_SoC(CVE2) "
          "| ΔA_logic (mm²) | ΔA_logic / A_logic(CVE2) | CPU subsystem (mm²) | ΔA_CPU (kGE) | A_CPU / A_CPU(CVE2) "
          "| WNS (ns) | f_max (MHz, derived) |")
        w("|---|---|---|---|---|---|---|---|---|---|---|---|")
        Tb, rb = ref_run(res[BASE])
        if rb:
            b = rb["d"]
            w(f"| {BASE} | {Tb} | {mm2(b['total'])} | – | – | – | – | {mm2(b.get(CPU))} | – | – "
              f"| {f3(b['wns'])} | {f1(b.get('f_max'))} |")
        for cfg in vec:
            T, r = ref_run(res[cfg])
            Tb, rb = base_run(res, T) if r else (None, None)
            if not r or not rb:
                w(f"| {cfg} | – | ({'no successful CVE2 compile' if r else 'no successful compile'}) |" + "|" * 9)
                continue
            d, o = r["d"], overhead(r["d"], rb["d"])
            w(f"| {cfg} | {T} / {Tb} | {mm2(d['total'])} | {mm2(o.get('d_soc'))} | {pct_s(o.get('d_soc_pct'), True)} "
              f"| {mm2(o.get('d_logic'))} | {pct_s(o.get('d_logic_pct'), True)} | {mm2(d.get(CPU))} "
              f"| {kge(o.get('d_cpu'), d['nand2_area'])} "
              f"| {f2(o.get('cpu_ratio'))}× | {f3(d['wns'])} | {f1(d.get('f_max'))} |")
        w("")
        w("Both architectures use the same CVE2 core and SoC; ANT-V's vector extension is inside `cpu_subsystem_i` and "
          "its vector registers are in the SoC SRAM, which is identical in all configurations. ΔA_CPU is therefore the "
          "logic cost of the vector extension (including any change ANT-V makes to the scalar pipeline).")
        w("")

    # ---- power
    w("## 8. Power (leakage only)")
    w("")
    w("| Config | T (ns) | Total leakage (mW) | CPU subsystem leakage (mW) | Memory subsystem leakage (mW) |")
    w("|---|---|---|---|---|")
    for cfg, c in res.items():
        T, r = ref_run(c)
        if r:
            p = r["power"]
            g = lambda k: f3(p.get(k, {}).get("leak_mW"))
            w(f"| {cfg} | {T} | {g('core_v_mini_mcu')} | {g(CPU)} | {g('memory_subsystem_i')} |")
    w("")
    w(f"Leakage at `{p0.get('op_cond', '?')}` (worst-case corner). Dynamic power is **not reported**: `report_power` was "
      "run without switching activity (default toggle rates, no SAIF), ideal clocks and zero wire load, so its dynamic "
      "numbers are not meaningful. Use gate-level simulation activity (SAIF) or PrimeTime PX for dynamic power.")
    w("")

    # ---- caveats
    w("## 9. Notes and limitations")
    w("")
    notes = [
        "Synthesis-only results: ideal clocks, no clock-tree, zero wire-load model (no net parasitics), no placement. "
        "Post-layout timing will be worse and area larger (clock tree, buffering, hold fixing).",
        "Hold slack is reported before clock-tree synthesis; hold violations are normally fixed during P&R.",
        "Worst-case corner for standard cells and SRAMs; f_max at typical conditions would be higher.",
        "I/O delays are 0, so paths from/to I/O ports are optimistic.",
        "Hierarchy is preserved (`-no_autoungroup -no_boundary_optimization`, no retiming) to measure blocks "
        "separately; a flattened, retimed compile would give somewhat smaller area / higher f_max.",
        "The SRAM area (16 macros, 512 KiB) dominates the total and is identical in all configurations.",
        "ANT-V's vector registers (32 × VLEN bits) occupy part of the SoC SRAM (`vrf` section, 64 KiB): they cost no "
        "logic area here, but that SRAM is not available to programs. VLEN is limited to 16384 bits by this section.",
        "The ANT-V configurations differ only in VLEN (see §3).",
        "Max-transition / max-capacitance violations reported by `report_qor` (design rules) are listed in "
        "`results.json` (`max_trans_viol`, `max_cap_viol`).",
    ]
    for n in notes:
        w(f"- {n}")
    w("")
    w("## 10. Files")
    w("")
    w("- `<CFG>/meta.json`: parameters, exact commands, git revision, timing of the run.")
    w("- `<CFG>/core_v_mini_mcu_pkg.sv`, `core_v_mini_mcu.sv`, `cpu_subsystem.sv`: generated RTL configuration that was synthesized.")
    w("- `<CFG>/elab/`: elaboration log, `reference_elab.rpt`, errors.")
    w("- `<CFG>/T<period>/`: `qor.rpt`, `area.rpt` (hierarchical), `timing_worst10.rpt`, `timing_index200.rpt`, "
      "`timing_hold.rpt`, `power.rpt`, `clock_gating.rpt`, `clocks.rpt`, `synth.log`, `metrics_dc.txt`, `command.txt`.")
    w("- `dc_flow/`: DC scripts used (dc_script, libraries, constraints, metrics).")
    w("- `main_tree_vs_<rev>.patch`: uncommitted changes of the tree at run time.")
    w("")
    return "\n".join(L)


def flat(res):
    rows = []
    for cfg, c in res.items():
        for T, r in c["runs"].items():
            d, q = r["d"], r["qor"]
            g = q.get("groups", {}).get("SYSTEM_CLK", {})
            # overhead vs. the CVE2 run at the same period (if it compiled)
            b = ok_runs(res[BASE]).get(T) if cfg != BASE and BASE in res and r["status"] == "OK" else None
            o = overhead(d, b["d"]) if b else {}
            row = {"config": cfg, "period_ns": float(T), "status": r["status"],
                   "rv32vx": rv32vx(c), "vlen": c["pkg"].get("VLEN") if rv32vx(c) else None,
                   "total_area_um2": d.get("total"), "sram_area_um2": d.get("macro"),
                   "stdcell_area_um2": d.get("stdcell"), "top_glue_um2": d.get("top_glue"),
                   "nand2_area_um2": d.get("nand2_area"),
                   "wns_ns": d.get("wns"), "tns_ns": g.get("tns"), "violating_paths": g.get("nvp"),
                   "t_min_ns": d.get("t_min"), "f_max_mhz": d.get("f_max"), "met": d.get("met"),
                   "antv_blocks_area_um2": d.get("antv_total"),
                   "cpu_pct_total": d.get("cpu_pct_total"), "cpu_pct_logic": d.get("cpu_pct_logic"),
                   "delta_total_vs_cve2_um2": o.get("d_soc"), "delta_stdcell_vs_cve2_um2": o.get("d_logic"),
                   "delta_cpu_vs_cve2_um2": o.get("d_cpu"), "cpu_ratio_vs_cve2": o.get("cpu_ratio"),
                   "leak_total_mW": r["power"].get("core_v_mini_mcu", {}).get("leak_mW"),
                   "leak_cpu_mW": r["power"].get(CPU, {}).get("leak_mW"),
                   "leaf_cells": q.get("leaf_cells"), "seq_cells": q.get("seq_cells"),
                   "max_trans_viol": q.get("max_trans_viol"), "max_cap_viol": q.get("max_cap_viol"),
                   "dc_elapsed_s": r["log"].get("elapsed_s"), "dc_mem_MB": r["log"].get("mem_MB"),
                   "crit_start": r["metrics"].get("setup.SYSTEM_CLK.startpoint"),
                   "crit_end": r["metrics"].get("setup.SYSTEM_CLK.endpoint"),
                   "crit_blocks": r["metrics"].get("setup.SYSTEM_CLK.blocks")}
            for s in SUBSYSTEMS:
                row[f"area_{s}_um2"] = d.get(s)
            for mod in ANTV_MODULES:
                row[f"area_{mod}_um2"] = d.get("antv_blocks", {}).get(mod)
            rows.append(row)
    return rows


def main():
    rd = os.path.abspath(sys.argv[1])
    res = collect(rd)
    with open(os.path.join(rd, "REPORT.md"), "w") as f:
        f.write(report(rd, res))
    rows = flat(res)
    with open(os.path.join(rd, "results.json"), "w") as f:
        json.dump({"runs": rows, "configs": {k: {"meta": v["meta"], "core_v_mini_mcu_pkg": v["pkg"]}
                                             for k, v in res.items()}}, f, indent=2)
    if rows:
        keys = list(rows[0].keys())
        with open(os.path.join(rd, "results.csv"), "w", newline="") as f:
            wr = csv.DictWriter(f, fieldnames=keys)
            wr.writeheader()
            wr.writerows(rows)
    print(f"report: {os.path.join(rd, 'REPORT.md')}")


if __name__ == "__main__":
    main()
