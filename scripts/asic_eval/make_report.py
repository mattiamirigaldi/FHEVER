#!/usr/bin/env python3
"""Build REPORT.md, results.json and results.csv from an ASIC evaluation run.

Usage: make_report.py <RESULTS_DIR>

<RESULTS_DIR>/<CFG>/meta.json          written by run_asic_eval.sh
<RESULTS_DIR>/<CFG>/vproc_config.sv    Vicuna configuration actually built
<RESULTS_DIR>/<CFG>/T<period>/         DC reports of one compile:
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

ORDER = ["LOW", "MEDIUM", "HIGH", "CVE2V"]
REF_PERIOD = os.environ.get("REF_PERIOD", "14")   # common to all configurations; override with REF_PERIOD=13
SUBSYSTEMS = ["v_core", "cpu_subsystem_i", "memory_subsystem_i", "peripheral_subsystem_i",
              "ao_peripheral_subsystem_i", "debug_subsystem_i", "system_bus_i"]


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


def parse_vproc_config(txt):
    d = {}
    for m in re.finditer(r"parameter\s+(?:\w+\s+)*?(?:\[[^\]]*\]\s*)?(\w+)\s*(\[[^\]]*\])?\s*=\s*([^;]+);", txt):
        d[m.group(1)] = m.group(3).strip()
    return d


# ----------------------------------------------------------------------------- collection
def collect(rd):
    res = {}
    for cfg in ORDER:
        cdir = os.path.join(rd, cfg)
        if not os.path.isdir(cdir):
            continue
        meta = json.loads(read(os.path.join(cdir, "meta.json")) or "{}")
        c = {"meta": meta, "vproc": parse_vproc_config(read(os.path.join(cdir, "vproc_config.sv"))),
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
    d["vicuna_children"] = {k.split("/", 1)[1]: v["total"] for k, v in a.items()
                            if k.startswith("v_core/") and k.count("/") == 1}
    nand = [num(v) for k, v in m.items() if k.startswith("nand2_area.")]
    nand = [x for x in nand if x]
    d["nand2_area"] = nand[0] if nand else None
    v = d.get("v_core")
    if v and d["total"]:
        d["vicuna_pct_total"] = 100 * v / d["total"]
        d["soc_wo_vicuna"] = d["total"] - v
        d["vicuna_overhead_pct"] = 100 * v / (d["total"] - v)
        if d["stdcell"]:
            d["vicuna_pct_logic"] = 100 * v / d["stdcell"]
            d["logic_wo_vicuna"] = d["stdcell"] - v
            d["vicuna_overhead_logic_pct"] = 100 * v / (d["stdcell"] - v)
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


# ----------------------------------------------------------------------------- report
def report(rd, res):
    L = []
    w = L.append
    any_run = next((r for c in res.values() for r in c["runs"].values() if r["status"] == "OK"), None)
    m0 = any_run["metrics"] if any_run else {}
    p0 = any_run["power"] if any_run else {}
    nand = any_run["d"]["nand2_area"] if any_run else None
    dc_ver = (any_run["log"]["version"] if any_run else None) or read(os.path.join(rd, "dc_version.txt")).strip()

    w("# ASIC synthesis results: X-HEEP + Vicuna (LOW / MEDIUM / HIGH) and X-HEEP + CVE2-V")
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
    w("- **Top level:** `core_v_mini_mcu` (no pad ring). For the Vicuna configurations Vicuna (`v_core`) is instantiated "
      "inside `core_v_mini_mcu` and connected to the CV32E40X through the CORE-V-XIF, with one-entry issue and result "
      "buffers between the two (top-level logic, reported as *top-level glue*).")
    w("- **Elaboration:** once per configuration (`elaborate core_v_mini_mcu -parameters X_EXT=…,COREV_PULP=0,FPU=0`); "
      "the elaborated design (`precompiled.ddc`) is then compiled once per clock period. Each elaboration is checked for "
      "zero `Error` messages and zero unresolved references (LINK-5); for the Vicuna configurations the elaborated "
      "`vproc_vregfile` must carry the requested `VREG_W`, for CVE2-V no `vproc_*` module may be present.")
    w(f"- **Compile:** `compile_ultra -no_autoungroup -no_boundary_optimization -timing -gate_clock` "
      f"(DIAG_MODE={m0.get('diag_mode', '?')}): hierarchy preserved so that Vicuna and the CPU subsystem can be "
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
    w("- **Vicuna overhead (derived):** area of the `v_core` hierarchy divided by the area of the rest of the SoC "
      "(total − `v_core`) of the same run. The XIF buffers in the top level are not included in `v_core` "
      "(see *top-level glue*).")
    w("")

    # ---- configurations
    w("## 3. Configurations")
    w("")
    vic = [c for c in res if c != "CVE2V"]
    if vic:
        keys = [("VREG_W", "VLEN = VREG_W (bits)"), ("VREG_TYPE", "VREG_TYPE"), ("VPORT_RD_CNT", "VRF read ports"),
                ("VPORT_RD_W", "VRF read-port widths"), ("VPORT_WR_CNT", "VRF write ports"),
                ("VPORT_WR_W", "VRF write-port widths"), ("PIPE_CNT", "Pipelines"), ("PIPE_UNITS", "Units per pipeline"),
                ("PIPE_W", "Pipeline datapath widths"), ("VLSU_QUEUE_SZ", "VLSU queue size"), ("MUL_TYPE", "MUL_TYPE"), ("ASYNC_RESET", "ASYNC_RESET"),
                ("INSTR_QUEUE_SZ", "Instruction queue size")]
        w("| Parameter | " + " | ".join(vic) + " |")
        w("|---|" + "---|" * len(vic))
        w("| `make config-vicuna` inputs | " + " | ".join(
            "`" + " ".join(f"{k}={v}" for k, v in res[c]["meta"].get("params", {}).items()) + "`" for c in vic) + " |")
        for k, lab in keys:
            w(f"| {lab} (`{k}`) | " + " | ".join(f"`{res[c]['vproc'].get(k, '?')}`" for c in vic) + " |")
        w("| Host CPU | " + " | ".join("CV32E40X, X_EXT=1" for _ in vic) + " |")
        w("")
    if "CVE2V" in res:
        p = res["CVE2V"]["meta"].get("params", {})
        w(f"CVE2V: CPU = CVE2 (`cv32e20`) with vector extension (`RV32VX=1`, `VLEN={p.get('VLEN', '?')}`), "
          f"`MEMORY_BANKS=16`, no Vicuna, X_EXT=0. {res['CVE2V']['meta'].get('note', '')}. "
          "Its vector register file is mapped in the SoC SRAM, not in dedicated logic.")
        w("")
    w("ASIC implementation options of Vicuna (set through `make config-vicuna`, see `config.mk`): "
      "`VREG_TYPE=VREG_ASIC` (vector register file = one flip-flop array of 32 × VLEN bits shared by all read "
      "ports; the FPGA flow uses `VREG_GENERIC`, which keeps one copy per read/write-port pair), "
      "`MUL_TYPE=MUL_GENERIC` (no FPGA DSP primitives), `ASYNC_RESET=1` (asynchronous active-low reset, as the "
      "rest of X-HEEP). `TARGET_TECH` is not read by the Makefile nor by the `vproc_config` generator.")
    w("")

    # ---- area at reference period
    w(f"## 4. Area (reference clock period {REF_PERIOD} ns)")
    w("")
    hdr = "| Config | Period (ns) | Total area (mm²) | SRAM macros (mm²) | Std-cell logic (mm²) | Vicuna `v_core` (mm²) | CPU subsystem (mm²) | Vicuna % of total | Vicuna % of logic | Vicuna overhead vs. SoC w/o Vicuna | Vicuna overhead vs. logic w/o Vicuna | Logic (kGE) | Vicuna (kGE) | CPU subsystem (kGE) |"
    w(hdr)
    w("|---" * (hdr.count("|") - 1) + "|")
    for cfg, c in res.items():
        T, r = ref_run(c)
        if not r:
            w(f"| {cfg} | – | (no successful compile) |||||||||||| ")
            continue
        d = r["d"]
        w(f"| {cfg} | {T} | {mm2(d['total'])} | {mm2(d['macro'])} | {mm2(d['stdcell'])} | {mm2(d.get('v_core'))} "
          f"| {mm2(d.get('cpu_subsystem_i'))} | {f1(d.get('vicuna_pct_total'))}% | {f1(d.get('vicuna_pct_logic'))}% "
          f"| +{f1(d.get('vicuna_overhead_pct'))}% | +{f1(d.get('vicuna_overhead_logic_pct'))}% "
          f"| {kge(d['stdcell'], d['nand2_area'])} | {kge(d.get('v_core'), d['nand2_area'])} "
          f"| {kge(d.get('cpu_subsystem_i'), d['nand2_area'])} |")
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
    w("| Config | Smallest met period (ns) | Area there (mm²) | Vicuna there (mm²) | Best f_max estimate over all runs (MHz) |")
    w("|---|---|---|---|---|")
    for cfg, c in res.items():
        runs = ok_runs(c)
        met = sorted([T for T, r in runs.items() if r["d"].get("met")], key=float)
        fbest = max([r["d"]["f_max"] for r in runs.values() if r["d"].get("f_max")], default=None)
        if met:
            r = runs[met[0]]
            w(f"| {cfg} | {met[0]} | {mm2(r['d']['total'])} | {mm2(r['d'].get('v_core'))} | {f1(fbest)} |")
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

    # ---- vicuna internals
    if vic:
        w(f"## 6. Vicuna internal area breakdown (reference period {REF_PERIOD} ns, µm²)")
        w("")
        def big_children(cfg):
            T, r = ref_run(res[cfg])
            if not r or not r["d"].get("v_core"):
                return {}
            tot = r["d"]["v_core"]
            return {k: v for k, v in r["d"]["vicuna_children"].items()
                    if not k.startswith("clk_gate_") and v >= 0.005 * tot}
        names = sorted({k for c in vic for k in big_children(c)})
        w("| Vicuna sub-block | " + " | ".join(vic) + " |")
        w("|---|" + "---|" * len(vic))
        for n in names:
            cells = []
            for cfg in vic:
                T, r = ref_run(res[cfg])
                v = r["d"]["vicuna_children"].get(n) if r else None
                tot = r["d"].get("v_core") if r else None
                cells.append("–" if v is None else f"{v:,.0f} ({100 * v / tot:.1f}%)" if tot else f0(v))
            w(f"| `{n}` | " + " | ".join(cells) + " |")
        cells = []
        for cfg in vic:
            T, r = ref_run(res[cfg])
            tot = r["d"].get("v_core") if r else None
            if not tot:
                cells.append("–")
                continue
            other = tot - sum(big_children(cfg).values())
            cells.append(f"{other:,.0f} ({100 * other / tot:.1f}%)")
        w("| other (sub-blocks < 0.5%, clock gates, local logic) | " + " | ".join(cells) + " |")
        w("| **`v_core` total** | " + " | ".join(
            f0((ref_run(res[c])[1] or {"d": {}})["d"].get("v_core")) for c in vic) + " |")
        w("")
        w("`genblkN[i].pipe` are the vector pipelines (execution units, operand/result buffers); `vregfile` is the "
          "vector register file (32 × VLEN bits).")
        w("")

    # ---- comparison with CVE2V
    if "CVE2V" in res and vic:
        w(f"## 7. Vicuna configurations vs. CVE2-V baseline (period {REF_PERIOD} ns)")
        w("")
        Tb, rb = ref_run(res["CVE2V"])
        if rb:
            b = rb["d"]
            w("| Config | Total area (mm²) | Δ total vs. CVE2V | Std-cell logic (mm²) | Δ logic vs. CVE2V | CPU subsystem (mm²) | Vector unit (mm²) | WNS @ ref. period (ns) | f_max (MHz, derived) |")
            w("|---|---|---|---|---|---|---|---|---|")
            w(f"| CVE2V (T={Tb}) | {mm2(b['total'])} | – | {mm2(b['stdcell'])} | – | {mm2(b.get('cpu_subsystem_i'))} "
              f"| in CPU subsystem | {f3(b['wns'])} | {f1(b.get('f_max'))} |")
            for cfg in vic:
                T, r = ref_run(res[cfg])
                if not r:
                    continue
                d = r["d"]
                w(f"| {cfg} (T={T}) | {mm2(d['total'])} | {100 * (d['total'] / b['total'] - 1):+.1f}% | {mm2(d['stdcell'])} "
                  f"| {100 * (d['stdcell'] / b['stdcell'] - 1):+.1f}% | {mm2(d.get('cpu_subsystem_i'))} | {mm2(d.get('v_core'))} "
                  f"| {f3(d['wns'])} | {f1(d.get('f_max'))} |")
            w("")
            w("CVE2-V integrates its vector unit in the CPU pipeline (`cpu_subsystem_i`) and keeps the vector registers "
              "in SRAM; Vicuna is a separate coprocessor with a dedicated register file. The host CPUs differ "
              "(CVE2 vs. CV32E40X).")
            w("")

    # ---- power
    w("## 8. Power (leakage only)")
    w("")
    w("| Config | T (ns) | Total leakage (mW) | Vicuna leakage (mW) | CPU subsystem leakage (mW) | Memory subsystem leakage (mW) |")
    w("|---|---|---|---|---|---|")
    for cfg, c in res.items():
        T, r = ref_run(c)
        if r:
            p = r["power"]
            g = lambda k: f3(p.get(k, {}).get("leak_mW"))
            w(f"| {cfg} | {T} | {g('core_v_mini_mcu')} | {g('v_core')} | {g('cpu_subsystem_i')} | {g('memory_subsystem_i')} |")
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
        "ASIC and FPGA results use different Vicuna register-file implementations (`VREG_ASIC` vs. `VREG_GENERIC`) "
        "and reset styles (asynchronous vs. synchronous); the vector register file is still flip-flop based (no SRAM "
        "macro: Vicuna needs several same-cycle read ports and combinational read).",
        "HIGH uses `VMEM_W=32` instead of 512 (X-HEEP data bus and `XIF_MEM_W` are 32 bits).",
        "Vicuna RTL was modified: (1) for Design Compiler 2020.09, `function static` → `function automatic` and the "
        "computed address-width parameter arrays `VADDR_*` changed from unpacked to packed (no functional change); "
        "(2) the upstream `VREG_ASIC` register file wrote its array from one `always_ff` per read/write-port pair "
        "(multiple drivers, not synthesizable) and was rewritten with a single write process; (3) `VREG_TYPE`, "
        "`MUL_TYPE` and `ASYNC_RESET` made configurable in `config.mk`. See `main_tree_vs_<rev>.patch`.",
        "Max-transition / max-capacitance violations reported by `report_qor` (design rules) are listed in "
        "`results.json` (`max_trans_viol`, `max_cap_viol`).",
    ]
    for n in notes:
        w(f"- {n}")
    w("")
    w("## 10. Files")
    w("")
    w("- `<CFG>/meta.json`: parameters, exact commands, git revision, timing of the run.")
    w("- `<CFG>/vproc_config.sv`, `core_v_mini_mcu_pkg.sv`, `core_v_mini_mcu.sv`: generated RTL configuration that was synthesized.")
    w("- `<CFG>/elab/`: elaboration log, `reference_elab.rpt`, errors.")
    w("- `<CFG>/T<period>/`: `qor.rpt`, `area.rpt` (hierarchical), `timing_worst10.rpt`, `timing_index200.rpt`, "
      "`timing_hold.rpt`, `power.rpt`, `clock_gating.rpt`, `clocks.rpt`, `synth.log`, `metrics_dc.txt`, `command.txt`.")
    w("- `dc_flow/`: DC scripts used (dc_script, libraries, constraints, metrics).")
    w("- `main_tree_vs_<rev>.patch`: uncommitted changes of the main tree at run time.")
    w("")
    return "\n".join(L)


def flat(res):
    rows = []
    for cfg, c in res.items():
        for T, r in c["runs"].items():
            d, q = r["d"], r["qor"]
            g = q.get("groups", {}).get("SYSTEM_CLK", {})
            row = {"config": cfg, "period_ns": float(T), "status": r["status"],
                   "total_area_um2": d.get("total"), "sram_area_um2": d.get("macro"),
                   "stdcell_area_um2": d.get("stdcell"), "top_glue_um2": d.get("top_glue"),
                   "nand2_area_um2": d.get("nand2_area"),
                   "wns_ns": d.get("wns"), "tns_ns": g.get("tns"), "violating_paths": g.get("nvp"),
                   "t_min_ns": d.get("t_min"), "f_max_mhz": d.get("f_max"), "met": d.get("met"),
                   "vicuna_pct_total": d.get("vicuna_pct_total"), "vicuna_pct_logic": d.get("vicuna_pct_logic"),
                   "vicuna_overhead_pct": d.get("vicuna_overhead_pct"),
                   "vicuna_overhead_logic_pct": d.get("vicuna_overhead_logic_pct"),
                   "leak_total_mW": r["power"].get("core_v_mini_mcu", {}).get("leak_mW"),
                   "leak_vicuna_mW": r["power"].get("v_core", {}).get("leak_mW"),
                   "leaf_cells": q.get("leaf_cells"), "seq_cells": q.get("seq_cells"),
                   "max_trans_viol": q.get("max_trans_viol"), "max_cap_viol": q.get("max_cap_viol"),
                   "dc_elapsed_s": r["log"].get("elapsed_s"), "dc_mem_MB": r["log"].get("mem_MB"),
                   "crit_start": r["metrics"].get("setup.SYSTEM_CLK.startpoint"),
                   "crit_end": r["metrics"].get("setup.SYSTEM_CLK.endpoint"),
                   "crit_blocks": r["metrics"].get("setup.SYSTEM_CLK.blocks")}
            for s in SUBSYSTEMS:
                row[f"area_{s}_um2"] = d.get(s)
            rows.append(row)
    return rows


def main():
    rd = os.path.abspath(sys.argv[1])
    res = collect(rd)
    with open(os.path.join(rd, "REPORT.md"), "w") as f:
        f.write(report(rd, res))
    rows = flat(res)
    with open(os.path.join(rd, "results.json"), "w") as f:
        json.dump({"runs": rows, "configs": {k: {"meta": v["meta"], "vproc_config": v["vproc"]}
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
