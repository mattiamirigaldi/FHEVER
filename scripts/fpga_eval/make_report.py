#!/usr/bin/env python3
"""Assemble REPORT.md (and results.json) from the per-configuration results
produced by run_fpga_eval.sh / extract_metrics.tcl.

Usage: make_report.py <results_dir>

Expected layout:
  <results_dir>/<CFG>/meta.json
  <results_dir>/<CFG>/core_v_mini_mcu_pkg.sv
  <results_dir>/<CFG>/logs/{synth_runme.log,errors.txt}
  <results_dir>/<CFG>/vivado_reports/*_utilization_synth.rpt
  <results_dir>/<CFG>/metrics/{metrics.json,util_*.rpt,timing_summary.rpt,power.rpt}   (routed)
  <results_dir>/<CFG>/metrics/util_*_SYNTH.rpt                                          (synth-only)
"""
import json
import re
import sys
from pathlib import Path

ORDER = ["CVE2", "VLEN2048", "VLEN4096"]
BASE = "CVE2"                       # scalar baseline; the others are ANT-V
HCOLS = ["Total LUTs", "Logic LUTs", "LUTRAMs", "SRLs", "FFs", "RAMB36", "DSP Blocks"]
TOP = "xilinx_core_v_mini_mcu_wrapper"
CPU = "cpu_subsystem_i"             # contains the CVE2 / ANT-V core (incl. ANT-V's vector logic)
SUBS = [CPU, "memory_subsystem_i", "ao_peripheral_subsystem_i",
        "peripheral_subsystem_i", "debug_subsystem_i", "system_bus_i", "(core_v_mini_mcu_i)",
        "pad_control_i", "pad_ring_i", "rstgen_i", "(" + TOP + ")"]
SUB_LABEL = {"(core_v_mini_mcu_i)": "core_v_mini_mcu_i own logic",
             "(" + TOP + ")": "FPGA wrapper own logic"}
STAGE_LABEL = {"route": "post-route", "synth": "post-synthesis"}
# RTL modules ANT-V adds to (or substitutes in) the CVE2 core (its cve2_vector.core).
# Found in the CPU hierarchy by module name, whatever their instance path.
ANTV_MODULES = ["cve2_vrf_interface", "cve2_agu", "cve2_lsu_interface", "cve2_dmem_switch",
                "cve2_cs_registers_vec", "cve2_multdiv_fast_fracturable", "cve2_fracturable_adder"]
CPU_DEPTH = 3                       # CPU breakdown: levels below cpu_subsystem_i


# --------------------------------------------------------------------------- parsers
def parse_flat_util(path):
    """Return {site_type: (used, available, util%)}; first occurrence wins, '*' stripped."""
    out = {}
    if not Path(path).exists():
        return out
    for line in Path(path).read_text().splitlines():
        m = re.match(r"^\|\s*([^|]+?)\s*\|\s*([\d.]+)\s*\|\s*([\d.]*)\s*\|\s*([\d.]*)\s*\|\s*([\d.]*)\s*\|\s*([\d.<]*)\s*\|", line)
        if m:
            name = m.group(1).strip().rstrip("*").strip()
            if name not in out:
                out[name] = (float(m.group(2)), float(m.group(5)) if m.group(5) else None, m.group(6) or None)
    return out


def parse_hier_util(path):
    """Return list of (depth, full_path, module, {col: number})."""
    rows, header, stack = [], None, []
    if not Path(path).exists():
        return None
    for line in Path(path).read_text().splitlines():
        if not line.startswith("|"):
            continue
        cells = line.split("|")[1:-1]
        if header is None:
            if cells and cells[0].strip() == "Instance":
                header = [c.strip() for c in cells]
            continue
        inst = cells[0]
        name = inst.strip()
        depth = (len(inst) - len(inst.lstrip(" ")) - 1) // 2
        vals = {}
        for h, c in zip(header[2:], cells[2:]):
            try:
                vals[h] = float(c.strip()) if "." in c else int(c.strip())
            except ValueError:
                vals[h] = None
        stack = stack[:depth] + [name]
        rows.append((depth, "/".join(stack), cells[1].strip(), vals))
    return rows


def hier_lookup(rows, name):
    for d, p, m, v in rows or []:
        if p == name or p.endswith("/" + name):
            return v
    return None


def parse_timing_summary(path):
    if not Path(path).exists():
        return {}
    txt = Path(path).read_text()
    m = re.search(r"Design Timing Summary.*?-{5,}.*?\n\s*\n?\s*WNS.*?\n\s*-+.*?\n\s*(.+?)\n", txt, re.S)
    if not m:
        return {}
    keys = ["WNS", "TNS", "TNS_fail", "TNS_total", "WHS", "THS", "THS_fail", "THS_total"]
    return dict(zip(keys, m.group(1).split()))


def parse_inter_clock(path):
    if not Path(path).exists():
        return []
    txt = Path(path).read_text()
    m = re.search(r"\| Inter Clock Table.*?-{20,}\s*\n(.*?)\n\n\n", txt, re.S)
    rows = []
    if m:
        for line in m.group(1).splitlines():
            f = line.split()
            if len(f) >= 5 and re.match(r"^-?[\d.]+$", f[2]):
                rows.append((f[0], f[1], float(f[2]), float(f[3]), int(f[4])))
    return rows


def parse_power(path):
    out = {}
    if not Path(path).exists():
        return out
    for line in Path(path).read_text().splitlines():
        for k in ["Total On-Chip Power (W)", "Dynamic (W)", "Device Static (W)", "Confidence Level"]:
            if line.startswith("| " + k) and k not in out:
                out[k] = line.split("|")[2].strip()
    return out


def sv_int(v):
    m = re.match(r"(\d+)'s?([bdh])([0-9a-fA-F_]+)", v)
    if not m:
        return v
    return int(m.group(3).replace("_", ""), {"b": 2, "d": 10, "h": 16}[m.group(2)])


def parse_synth_params(path):
    """Modules Vivado synthesized, and the parameter values it elaborated for the
    CPU top `cve2_top` (one entry per unique parameterization)."""
    if not Path(path).exists():
        return None
    res, mods = {"cve2_top": []}, set()
    cur, params = None, None
    for line in Path(path).read_text(errors="replace").splitlines():
        m = re.search(r"synthesizing module '(\w+)'", line)
        if m and "done synthesizing" not in line:
            if cur in res:
                res[cur].append(params)
            cur, params = re.sub(r"__parameterized\d+$", "", m.group(1)), {}
            mods.add(cur)
            continue
        m = re.match(r"\s+Parameter (\w+) bound to: (\S+)", line)
        if m and params is not None:
            params[m.group(1)] = sv_int(m.group(2))
    if cur in res:
        res[cur].append(params)
    res["modules"] = mods
    return res


def parse_pkg(path):
    out = {}
    if Path(path).exists():
        txt = Path(path).read_text()
        for k in ["CpuType", "VLEN", "RV32VX", "MEM_SIZE", "NUM_BANKS", "NUM_BANKS_IL"]:
            m = re.search(r"localparam\s+[^=]*\b" + k + r"\s*=\s*([^;]+);", txt)
            if m:
                out[k] = m.group(1).strip()
    return out


def parse_overutil(path):
    """[(resource, required, available)] from placement over-utilization errors."""
    out = []
    if Path(path).exists():
        for m in re.finditer(r"Resource utilization: (.+?) over-utilized.*?requires (\d+) of such cell types but only (\d+)",
                             Path(path).read_text()):
            out.append((m.group(1), int(m.group(2)), int(m.group(3))))
    return out


# --------------------------------------------------------------------------- helpers
def n0(v):
    return "–" if v is None else f"{int(round(v)):,}"


def pct(a, b, nd=1):
    return "–" if a is None or not b else f"{100.0 * a / b:.{nd}f}%"


def short(p):
    return re.sub(r"^x_heep_system_i/core_v_mini_mcu_i/", "", p or "")


def fnum(v, nd=3):
    return "–" if v is None else f"{v:.{nd}f}"


def sd(v):
    """Signed integer difference."""
    return "–" if v is None else f"{int(round(v)):+,}"


def antv_module(mod):
    """ANT-V module of a (possibly parameterized) module name, else None."""
    for m in ANTV_MODULES:
        if mod == m or mod.startswith(m + "_"):
            return m
    return None


def cpu_rows(chier):
    """Simplified CPU hierarchy: (path relative to cpu_subsystem_i, module, vals, depth), root first.
    Own-logic rows of the report ("(name)") become "<parent> [own logic]"."""
    out, seen = [], set()
    for d, p, mod, v in chier:
        parts = p.split("/")
        while parts and parts[0] == CPU:
            parts = parts[1:]
        if not parts:
            if "(root)" not in seen:
                seen.add("(root)")
                out.append((CPU + " (total)", re.sub(r"__parameterized\d+$", "", mod), v, 0))
            continue
        own = parts[-1].startswith("(")
        if own:
            parts = parts[:-1]
        key = ("/".join(parts) if parts else CPU) + (" [own logic]" if own else "")
        if key in seen:
            continue
        seen.add(key)
        out.append((key, re.sub(r"__parameterized\d+$", "", mod), dict(v), len(parts) + (1 if own else 0)))
    return out


def antv_blocks(rows):
    """ANT-V module instances in cpu_rows(): per-module sums, and the total over
    the outermost instances (a block nested in another ANT-V block counts once)."""
    inst = [(k, antv_module(m), v) for k, m, v, d in rows if antv_module(m) and not k.endswith("[own logic]")]
    per = {}
    for k, mod, v in inst:
        acc = per.setdefault(mod, {c: 0 for c in HCOLS})
        for c in HCOLS:
            acc[c] += v.get(c) or 0
    outer = [v for k, mod, v in inst if not any(k.startswith(o + "/") for o, _, _ in inst)]
    total = {c: sum(v.get(c) or 0 for v in outer) for c in HCOLS} if outer else None
    return per, total


# --------------------------------------------------------------------------- load
def load(rd):
    cfgs = {}
    for name in ORDER:
        d = rd / name
        if not (d / "meta.json").exists():
            continue
        c = {"name": name, "dir": d, "meta": json.loads((d / "meta.json").read_text())}
        md = d / "metrics"
        if (md / "metrics.json").exists():
            c["stage"] = "route"
            c["m"] = json.loads((md / "metrics.json").read_text())
            c["flat"] = parse_flat_util(md / "util_flat.rpt")
            c["hier"] = parse_hier_util(md / "util_hier_top.rpt")
            c["chier"] = parse_hier_util(md / "util_hier_cpu.rpt")
            c["ts"] = parse_timing_summary(md / "timing_summary.rpt")
            c["inter"] = parse_inter_clock(md / "timing_summary.rpt")
            c["pwr"] = parse_power(md / "power.rpt")
        elif (md / "util_hier_top_SYNTH.rpt").exists():
            c["stage"] = "synth"
            c["hier"] = parse_hier_util(md / "util_hier_top_SYNTH.rpt")
            c["chier"] = parse_hier_util(md / "util_hier_cpu_SYNTH.rpt")
        else:
            c["stage"] = None
        c["crows"] = cpu_rows(c["chier"]) if c.get("chier") else []
        c["antv"], c["antv_total"] = antv_blocks(c["crows"])
        synth_rpt = next(iter(sorted((d / "vivado_reports").glob("*_utilization_synth.rpt"))), None) \
            if (d / "vivado_reports").exists() else None
        c["synth_flat"] = parse_flat_util(synth_rpt) if synth_rpt else {}
        c["synth"] = parse_synth_params(d / "logs" / "synth_runme.log")
        c["pkg"] = parse_pkg(d / "core_v_mini_mcu_pkg.sv")
        c["overutil"] = parse_overutil(d / "logs" / "errors.txt")
        cfgs[name] = c
    return cfgs


# --------------------------------------------------------------------------- report
def main():
    rd = Path(sys.argv[1]).resolve()
    cfgs = load(rd)
    allc = [n for n in ORDER if n in cfgs]
    routed = [n for n in allc if cfgs[n]["stage"] == "route"]
    withhier = [n for n in allc if cfgs[n]["stage"] in ("route", "synth")]
    synth_only = [n for n in allc if cfgs[n]["stage"] == "synth"]
    vec = [n for n in allc if n != BASE]
    any_m = cfgs[routed[0]]["m"] if routed else {}
    T = any_m.get("sys_clock_period_ns")
    dev_luts = next((cfgs[n]["flat"]["CLB LUTs"][1] for n in routed if "CLB LUTs" in cfgs[n]["flat"]), 230400)

    def top(n):
        return hier_lookup(cfgs[n]["hier"], TOP) or {}

    def blk(n, b):
        return hier_lookup(cfgs[n]["hier"], b) or {}

    def rv32vx(n):
        p = cfgs[n]["pkg"].get("RV32VX")
        return p.endswith("1") if p is not None else cfgs[n]["meta"].get("params", {}).get("RV32VX") == "1"

    def vlen(n):
        return cfgs[n]["pkg"].get("VLEN", cfgs[n]["meta"].get("params", {}).get("VLEN", "?"))

    def status_label(n):
        s = cfgs[n]["meta"].get("status")
        if s == "OK":
            return "complete (post-route)"
        if s == "SYNTH_ONLY" or cfgs[n]["stage"] == "synth":
            return "post-synthesis only: does not fit the device" if cfgs[n]["overutil"] else "post-synthesis only"
        return "FAILED"

    # baseline for the overhead figures: CVE2, only compared at the same stage
    base = BASE if BASE in withhier else None

    def same_stage(n):
        return base is not None and cfgs[n]["stage"] == cfgs[base]["stage"]

    def names(lst):
        return ", ".join(f"`{n}`" for n in lst)

    def verb(lst, one, many):
        return one if len(lst) == 1 else many

    L = []
    w = L.append

    # ================================================================ header
    antv_cfgs = [o for o in ORDER if o != BASE]
    w(f"# FPGA Results: X-HEEP + CVE2 vs. X-HEEP + ANT-V ({' / '.join(antv_cfgs)})\n")
    w("**How to read this report**\n")
    w(f"- **Configurations.** `CVE2` is the baseline: X-HEEP with the scalar CVE2 core (`RV32VX=0`). {names(antv_cfgs)} are X-HEEP with ANT-V, the CVE2 core with an integrated subset of the RISC-V vector extension (`RV32VX=1`), at the vector lengths given in §4. ANT-V's vector logic is inside the CPU instance (`cpu_subsystem_i`) and its vector registers are in the SoC SRAM, so there is no separate vector unit.")
    stage_txt = []
    if routed:
        stage_txt.append(f"{names(routed)} {verb(routed, 'was', 'were')} fully implemented: their numbers are **post-route** (area after placement, timing after routing).")
    if synth_only:
        stage_txt.append(f"{names(synth_only)} {verb(synth_only, 'has', 'have')} only **post-synthesis** area and no timing. Post-synthesis and post-route numbers are not directly comparable; §6 compares all configurations at the post-synthesis stage.")
    failed = [n for n in allc if not cfgs[n]["stage"]]
    if failed:
        stage_txt.append(f"{names(failed)} {verb(failed, 'has', 'have')} no results (build failed).")
    w("- **Result stage.** " + (" ".join(stage_txt) if stage_txt else "No configuration has results yet."))
    w("- **Units.** Resource counts are absolute numbers of FPGA primitives: LUT = 6-input look-up table, FF = flip-flop, LUTRAM = LUT used as distributed RAM, DSP = DSP48E2 slice, BRAM36 = 36 Kb block RAM. Times are in ns and frequencies in MHz. Percentages say what they are a percentage of.")
    w("- **Notation.** `–` means not applicable or not available. `A_SoC` = area of the whole design, `A_CPU` = area of the CPU subsystem (`cpu_subsystem_i`, which contains ANT-V's vector logic), ΔA = A(ANT-V configuration) − A(CVE2) for the same resource.")
    w("- **Citable numbers** are in §1. All other sections show how they were obtained. The same data is in machine-readable form in `results.json` next to this file.\n")

    # ================================================================ 1. key results
    w("## 1. Key results\n")
    w("### 1.1 Area\n")
    w(f"Device: `{any_m.get('part','xczu7ev-ffvc1156-2-e')}` (AMD Zynq UltraScale+ ZU7EV on the ZCU104 board), with {n0(dev_luts)} LUTs available.\n")
    w("| Config | Stage | Fits device | SoC LUTs | SoC FFs | SoC LUTRAM | SoC DSP | SoC BRAM36 | CPU subsystem LUTs | CPU subsystem FFs | CPU subsystem LUTRAM | CPU subsystem DSP | CPU subsystem % of SoC LUTs | ANT-V vector blocks LUTs | ANT-V vector blocks FFs |")
    w("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for n in allc:
        c = cfgs[n]
        if not c["stage"]:
            w(f"| {n} | – | – | " + " | ".join(["–"] * 12) + " |")
            continue
        t, cpu, av = top(n), blk(n, CPU), c["antv_total"] or {}
        fits = "no" if c["overutil"] else "yes"
        bram = n0(t.get('RAMB36')) if c["stage"] == "route" else "– (see note)"
        w(f"| {n} | {STAGE_LABEL[c['stage']]} | {fits} | {n0(t.get('Total LUTs'))} | {n0(t.get('FFs'))} | {n0(t.get('LUTRAMs'))} | {n0(t.get('DSP Blocks'))} | {bram} | "
          f"{n0(cpu.get('Total LUTs'))} | {n0(cpu.get('FFs'))} | {n0(cpu.get('LUTRAMs'))} | {n0(cpu.get('DSP Blocks'))} | "
          f"{pct(cpu.get('Total LUTs'), t.get('Total LUTs')) if cpu else '–'} | {n0(av.get('Total LUTs'))} | {n0(av.get('FFs'))} |")
    w("")
    w("_CPU subsystem: scalar CVE2 for CVE2; CVE2 with ANT-V's vector extension for the ANT-V configurations. ANT-V vector blocks: instances of the modules ANT-V adds to the CVE2 core (§7); some may take over the function of scalar CVE2 modules, so the overhead figure is ΔA (§7)._\n")
    if synth_only:
        w("_Post-synthesis notes. (a) BRAM: the 16 SRAM banks are a Vivado IP core (`xilinx_mem_gen_8192`) synthesized separately, so post-synthesis reports do not count them; the SRAM configuration (16 banks, `MEM_SIZE = 0x80000`) is the same in all configurations. (b) SoC LUT/FF counts at this stage also exclude the small amount of logic inside that IP and the clock wizard. (c) Post-synthesis LUTRAM counts can be up to twice the post-placement counts (one LUT per `RAMD32` primitive before placement, two per LUT after; §6), so they are not directly comparable with post-route LUTRAM counts._\n")
    for n in allc:
        if cfgs[n]["overutil"]:
            ou = "; ".join(f"{r}: requires {n0(a)}, available {n0(b)} ({100*a/b:.0f}%)" for r, a, b in cfgs[n]["overutil"])
            w(f"{n} did not fit. Placement stopped on the over-utilization check ({ou}).\n")

    if routed:
        w("### 1.2 Timing (post-route; system clock constrained to "
          f"{T:.2f} ns = {1000/T:.1f} MHz)\n")
        w(f"| Config | Estimated f_max (MHz) | Critical-path minimum period T_min (ns) | Setup slack at {1000/T:.0f} MHz (ns) | Hold slack (ns) | Logic levels | Subsystems on the critical path |")
        w("|---|---|---|---|---|---|---|")
        for n in allc:
            c = cfgs[n]
            if c["stage"] != "route":
                w(f"| {n} | – (not implemented) | – | – | – | – | – |")
                continue
            cp, fm = c["m"].get("critical_path") or {}, c["m"].get("fmax") or {}
            w(f"| {n} | {fnum(fm.get('fmax_mhz'), 1)} | {fnum(fm.get('tmin_ns'))} | {fnum(cp.get('slack_ns'))} | {fnum((c['m'].get('whs_sys') or {}).get('slack_ns'))} | {cp.get('logic_levels') if cp.get('logic_levels') is not None else '–'} | {cp.get('subsystems','').replace(' -> ', ' → ')} |")
        w("")
        viol = [n for n in routed if any(v is not None and v < 0 for v in (
            (cfgs[n]["m"].get("critical_path") or {}).get("slack_ns"), (cfgs[n]["m"].get("whs_sys") or {}).get("slack_ns")))]
        met = (f"{names(viol)} {verb(viol, 'violates', 'violate')} setup or hold timing in the system clock domain at the constraint."
               if viol else "All implemented designs meet setup and hold timing in the system clock domain at the constraint.")
        w(f"_f_max is a SoC-level estimate taken from the post-route netlist at the {1000/T:.0f} MHz constraint (method in §8). It is set by the slowest register-to-register path in the whole SoC, which is not necessarily inside the vector logic; the last column shows where that path runs. {met} Failing inter-clock paths, if any, are listed in §8.3._\n")

    # ================================================================ 2. status
    w("## 2. Run status and provenance\n")
    w("| Config | Result | Source revision | Build time (min) | Notes |")
    w("|---|---|---|---|---|")
    for n in ORDER:
        if n not in cfgs:
            w(f"| {n} | not run | – | – | – |")
            continue
        m = cfgs[n]["meta"]
        rev = f"`{m.get('git_rev','?')}`"
        if m.get("git_dirty") == "1":
            rev += f" + uncommitted changes (diff sha256 `{m.get('git_diff_sha256','')[:12]}`)"
        else:
            rev += " (exact commit, no local changes)"
        note = m.get("note", "")
        if m.get("git_state_note"):
            note += (" " if note else "") + m["git_state_note"]
        w(f"| {n} | {status_label(n)} | {rev} | {m.get('duration_min','?')} | {note} |")
    w("")
    w("All configurations are built one after the other in the same working tree, each from a clean tree (`make clean-all`). Uncommitted changes at run time are saved as `main_tree_vs_<rev>.patch` in the results folder.\n")

    # ================================================================ 3. setup
    w("## 3. Experimental setup\n")
    pk = cfgs[allc[0]]["pkg"] if allc else {}
    w(f"- **Tool:** AMD Vivado {any_m.get('vivado_version','2022.2')}. The project is generated by FuseSoC (`make vivado-fpga FPGA_BOARD=zcu104`) and uses the default synthesis and implementation strategies (`Vivado Synthesis Defaults`, `Vivado Implementation Defaults`), with no design-specific directives.")
    w(f"- **Device:** `{any_m.get('part','xczu7ev-ffvc1156-2-e')}`, an AMD Zynq UltraScale+ MPSoC ZU7EV, speed grade -2, on the ZCU104 board. Only the programmable logic is used.")
    if T:
        w(f"- **Clock constraint:** the system clock is generated by an MMCM (`{any_m.get('sys_clock')}`) with a period of {T:.3f} ns ({1000/T:.2f} MHz). The JTAG (10 MHz) and SPI-slave (62.5 MHz) clocks are also constrained.")
    w(f"- **SoC:** X-HEEP (`configs/seal_embedded.hjson`) with {pk.get('NUM_BANKS','?')} SRAM banks and `MEM_SIZE = {pk.get('MEM_SIZE','?')}` (512 KiB) of on-chip SRAM, implemented in block RAM. The bus is one-to-M, and the peripheral set is the standard X-HEEP one. This configuration is the same in all builds: only `RV32VX` and VLEN change. ANT-V's vector registers use the `vrf` section of this SRAM (64 KiB at `0x70000`).")
    w("- **Data sources:** post-route results come from the routed checkpoint (`*_routed.dcp`), using `report_utilization` (post-placement counts) and `get_timing_paths` (slow process corner). Post-synthesis results come from the synthesis checkpoint and from Vivado's `*_utilization_synth.rpt`.\n")

    # ================================================================ 4. configurations
    w("## 4. Configurations\n")
    w("### 4.1 Build commands\n")
    for n in allc:
        m = cfgs[n]["meta"]
        w(f"**{n}**: {m.get('description','')}\n")
        w("```sh")
        for cmd in m.get("commands", []):
            w(cmd)
        w("```\n")

    if allc:
        w("### 4.2 CPU and vector-extension parameters\n")
        w("Build parameters, and the values in the generated `core_v_mini_mcu_pkg.sv` that was synthesized.\n")
        w("| Parameter | " + " | ".join(allc) + " |")
        w("|---|" + "---|" * len(allc))

        def row(label, fn):
            w(f"| {label} | " + " | ".join(str(fn(n)) for n in allc) + " |")

        row("`make mcu-gen` parameters", lambda n: "`" + " ".join(f"{k}={v}" for k, v in cfgs[n]["meta"].get("params", {}).items()) + "`")
        row("CPU (`CpuType`)", lambda n: f"`{cfgs[n]['pkg'].get('CpuType', '?')}`")
        row("`RV32VX`", lambda n: f"`{cfgs[n]['pkg'].get('RV32VX', '?')}`")
        row("Vector length VLEN (bits)", lambda n: vlen(n) if rv32vx(n) else "– (unused)")
        row("Vector register file (32 × VLEN)",
            lambda n: f"{32*int(vlen(n)):,} bits = {32*int(vlen(n))/8/1024:g} KiB" if rv32vx(n) and str(vlen(n)).isdigit() else "–")
        row("Vector register file location", lambda n: "SoC SRAM, `vrf` section (64 KiB at `0x70000`)" if rv32vx(n) else "–")
        row("`X_EXT` (coprocessor interface)", lambda n: "0")
        w("")

        w("**Cross-check against synthesis.** Parameter values Vivado reports elaborating for the CPU top `cve2_top` (`Parameter … bound to` in the synthesis log), the ANT-V modules it synthesized, and the number of ANT-V module instances left in the routed netlist (small modules may be flattened into their parent).\n")
        w("| Config | `cve2_top.RV32VX` | `cve2_top.VLEN` | `cve2_top.VRF_START_ADDR` | ANT-V modules synthesized | ANT-V module instances (routed) |")
        w("|---|---|---|---|---|---|")
        for n in allc:
            s = cfgs[n]["synth"] or {}
            p = (s.get("cve2_top") or [{}])[0] or {}
            addr = p.get("VRF_START_ADDR")
            mods = [m for m in ANTV_MODULES if m in s.get("modules", set())]
            w(f"| {n} | {p.get('RV32VX', '–')} | {p.get('VLEN', '–')} | {hex(addr) if isinstance(addr, int) else (addr or '–')} "
              f"| {', '.join(f'`{m}`' for m in mods) or ('none' if s else '–')} "
              f"| {(cfgs[n].get('m') or {}).get('n_antv_instances', '–')} |")
        w("")
        w("ANT-V keeps its 32 vector registers **in the SoC SRAM** (memory-mapped at `VRF_START_ADDR = 0x70000`), so it has no dedicated register-file logic; that storage is part of the block RAM that all designs share.\n")

    # ================================================================ 5. post-route area
    if routed:
        w("## 5. Area, post-route (whole design)\n")
        w("Post-placement `report_utilization` of the whole design. Percentages are of device capacity.\n")
        sites = [("CLB LUTs", "LUTs (total)"), ("LUT as Logic", "LUTs used as logic"), ("LUT as Distributed RAM", "LUTs used as distributed RAM (LUTRAM)"),
                 ("LUT as Shift Register", "LUTs used as shift registers"), ("CLB Registers", "Flip-flops"), ("CARRY8", "CARRY8"),
                 ("F7 Muxes", "F7 muxes"), ("F8 Muxes", "F8 muxes"), ("CLB", "Occupied CLBs"), ("Block RAM Tile", "BRAM36"),
                 ("URAM", "URAM"), ("DSPs", "DSP48E2")]
        w("| Resource | Available | " + " | ".join(routed) + " |")
        w("|---|---|" + "---|" * len(routed))
        for key, label in sites:
            avail = next((cfgs[n]["flat"][key][1] for n in routed if key in cfgs[n]["flat"]), None)
            cells = []
            for n in routed:
                u = cfgs[n]["flat"].get(key)
                cells.append("–" if not u else f"{n0(u[0])}" + (f" ({u[2]}%)" if u[2] else ""))
            w(f"| {label} | {n0(avail)} | " + " | ".join(cells) + " |")
        w("")
        w("_Post-placement LUT totals include LUT combining (two small functions packed into one 6-input LUT), so in the hierarchical tables a parent's LUT count can be slightly lower than the sum of its children._\n")

    # ================================================================ 6. post-synth area
    synth_all = [n for n in allc if cfgs[n]["synth_flat"]]
    if synth_all:
        w("## 6. Area, post-synthesis (all configurations at the same stage)\n")
        w("Vivado's post-synthesis utilization report (`*_utilization_synth.rpt`) for the whole design. Every configuration that synthesized reaches this stage, so use this table to compare configurations that did not all complete implementation. Post-synthesis counts are estimates: they do not include LUT combining or placement optimizations, so they differ slightly from the post-route counts in §5. Percentages are of device capacity; a value above 100% means the design does not fit.\n")
        keys = [("CLB LUTs", "LUTs (total)"), ("LUT as Logic", "LUTs used as logic"), ("LUT as Distributed RAM", "LUTRAM"),
                ("LUT as Shift Register", "Shift-register LUTs"), ("CLB Registers", "Flip-flops"), ("CARRY8", "CARRY8"),
                ("Block RAM Tile", "BRAM36"), ("DSPs", "DSP48E2")]
        w("| Resource | Available | " + " | ".join(synth_all) + " |")
        w("|---|---|" + "---|" * len(synth_all))
        for key, label in keys:
            avail = next((cfgs[n]["synth_flat"][key][1] for n in synth_all if key in cfgs[n]["synth_flat"] and cfgs[n]["synth_flat"][key][1]), None)
            cells = []
            for n in synth_all:
                u = cfgs[n]["synth_flat"].get(key)
                if not u and key in ("LUT as Distributed RAM", "LUT as Shift Register") and "CLB LUTs" in cfgs[n]["synth_flat"]:
                    u = (0, None, None)   # Vivado omits zero sub-rows
                cells.append("–" if not u else f"{n0(u[0])}" + (f" ({u[2]}%)" if u[2] else ""))
            w(f"| {label} | {n0(avail)} | " + " | ".join(cells) + " |")
        w("")
        w("_The SRAM banks (`xilinx_mem_gen_8192` IP, 16 instances) and the clock wizard are synthesized separately and appear as black boxes in this report, so post-synthesis BRAM36 counts do not include the SRAM; after implementation it is in BRAM (§5). The LUT/FF counts here likewise exclude the small amount of logic inside those IP cores, for all configurations equally._\n")
        for n in allc:
            if cfgs[n]["overutil"]:
                w(f"**Why {n} does not fit.** Placement stopped on the over-utilization check:\n")
                for r, a, b in cfgs[n]["overutil"]:
                    w(f"- {r}: requires {n0(a)}, available {n0(b)} ({100*a/b:.1f}% of the device)")
                w("")

    # ================================================================ 7. hierarchy
    w("## 7. Area breakdown by block\n")
    w("Hierarchical `report_utilization`. Columns are absolute counts. `% SoC LUT` / `% SoC FF` are the block's share of the whole design. The rows below `SoC total` list every block of the design, so they add up to the total, except that LUT combining can make the total a few LUTs lower than the sum.\n")
    for i, n in enumerate(withhier, 1):
        c = cfgs[n]
        t = top(n)
        w(f"### 7.{i} {n} ({STAGE_LABEL[c['stage']]})\n")
        w("| Block | " + " | ".join(HCOLS) + " | % SoC LUT | % SoC FF |")
        w("|---|" + "---|" * (len(HCOLS) + 2))
        for s in [TOP] + SUBS:
            v = t if s == TOP else hier_lookup(c["hier"], s)
            if not v:
                continue
            label = "SoC total" if s == TOP else SUB_LABEL.get(s, s)
            w(f"| {label} | " + " | ".join(n0(v.get(k)) for k in HCOLS)
              + f" | {pct(v.get('Total LUTs'), t.get('Total LUTs'))} | {pct(v.get('FFs'), t.get('FFs'))} |")
        w("")
        if c["crows"]:
            rows = c["crows"]
            ct = rows[0][2]
            w(f"CPU subsystem internal breakdown for {n}. Paths are relative to `{CPU}`; `[own logic]` is logic not inside any child block. Shown: blocks down to {CPU_DEPTH} levels with at least 0.5% of the CPU subsystem's LUTs or FFs, and every instance of an ANT-V module (marked *ANT-V*) at any depth.\n")
            w(f"| Block (path in {CPU}) | Module | " + " | ".join(HCOLS) + " | % of CPU subsystem LUTs |")
            w("|---|---|" + "---|" * (len(HCOLS) + 1))
            for key, mod, v, d in rows:
                is_antv = antv_module(mod) is not None and not key.endswith("[own logic]")
                big = (v.get("Total LUTs") or 0) >= 0.005 * (ct.get("Total LUTs") or 0) or (v.get("FFs") or 0) >= 0.005 * (ct.get("FFs") or 0)
                if d > 0 and not is_antv and (d > CPU_DEPTH or not big):
                    continue
                w(f"| {key} | {mod}{' (*ANT-V*)' if is_antv else ''} | " + " | ".join(n0(v.get(k)) for k in HCOLS) + f" | {pct(v.get('Total LUTs'), ct.get('Total LUTs'))} |")
            w("")

    # ================================================================ ANT-V blocks + overhead
    k = len(withhier)
    vec_h = [n for n in withhier if n != BASE]
    if withhier:
        k += 1
        w(f"### 7.{k} ANT-V vector blocks\n")
        w(f"Instances inside `{CPU}` of the modules ANT-V adds to the CVE2 core, found by module name; each cell is LUTs / FFs / DSPs, summed over all instances of the module. A module nested inside another ANT-V module is also included in its parent's row, so the module rows need not add up to the total, which counts outermost instances only. Some of these modules may take over the function of scalar CVE2 modules (e.g. the fracturable multiplier/divider), so their area is not all vector overhead.\n")
        w("| ANT-V module | " + " | ".join(f"{n} ({STAGE_LABEL[cfgs[n]['stage']]})" for n in withhier) + " |")
        w("|---|" + "---|" * len(withhier))

        def lfd(v):
            return "–" if not v else f"{n0(v.get('Total LUTs'))} / {n0(v.get('FFs'))} / {n0(v.get('DSP Blocks'))}"

        for mod in ANTV_MODULES:
            w(f"| `{mod}` | " + " | ".join(lfd(cfgs[n]["antv"].get(mod)) for n in withhier) + " |")
        w("| **ANT-V vector blocks total** (outermost instances) | " + " | ".join(lfd(cfgs[n]["antv_total"]) for n in withhier) + " |")
        w(f"| `{CPU}` total | " + " | ".join(lfd(blk(n, CPU)) for n in withhier) + " |")
        w("")

    if vec_h:
        k += 1
        w(f"### 7.{k} ANT-V overhead vs. CVE2 baseline\n")
        w(f"Definitions: `A_SoC` = whole design; `A_CPU` = CPU subsystem (`{CPU}`), which contains the CVE2 core and, for ANT-V, its vector logic; ΔA = A(ANT-V configuration) − A(CVE2) for the same resource. Both designs use the same CVE2 core and SoC, and ANT-V's vector registers are in the shared SoC SRAM, so ΔA is the cost of the vector extension (including any change ANT-V makes to the scalar pipeline). Values are compared only at the same stage (post-route with post-route).\n")
        w("| Metric | " + " | ".join(f"{n} ({STAGE_LABEL[cfgs[n]['stage']]})" for n in vec_h) + " |")
        w("|---|" + "---|" * len(vec_h))
        btop = top(base) if base else {}
        bcpu = blk(base, CPU) if base else {}

        def cmp(n, fn):
            return fn(n) if same_stage(n) else ("– (no CVE2 result)" if not base else "– (different stages)")

        for key, lab in [("Total LUTs", "LUT"), ("FFs", "FF"), ("LUTRAMs", "LUTRAM"), ("DSP Blocks", "DSP"), ("RAMB36", "BRAM36")]:
            cv = [blk(n, CPU).get(key) for n in vec_h]
            w(f"| A_CPU, {lab} | " + " | ".join(n0(a) for a in cv) + " |")
            if key in ("Total LUTs", "FFs"):
                w(f"| A_CPU / A_SoC, {lab} | " + " | ".join(pct(blk(n, CPU).get(key), top(n).get(key)) for n in vec_h) + " |")
                w(f"| ΔA_CPU vs. CVE2, {lab} | " + " | ".join(cmp(n, lambda n: sd(None if None in (blk(n, CPU).get(key), bcpu.get(key)) else blk(n, CPU)[key] - bcpu[key])) for n in vec_h) + " |")
                w(f"| A_CPU / A_CPU(CVE2), {lab} | " + " | ".join(cmp(n, lambda n: f"{blk(n, CPU)[key] / bcpu[key]:.2f}×" if blk(n, CPU).get(key) is not None and bcpu.get(key) else "–") for n in vec_h) + " |")
            w(f"| ΔA_SoC vs. CVE2, {lab} | " + " | ".join(cmp(n, lambda n: "–" if None in (top(n).get(key), btop.get(key)) else
                                                             sd(top(n)[key] - btop[key]) + (f" ({100 * (top(n)[key] / btop[key] - 1):+.1f}%)" if btop[key] else "")) for n in vec_h) + " |")
        if base in synth_all:
            b = cfgs[base]["synth_flat"]
            w("| ΔA_SoC vs. CVE2, LUT, both post-synthesis | " + " | ".join(
                sd(cfgs[n]['synth_flat']['CLB LUTs'][0] - b['CLB LUTs'][0]) if cfgs[n]["synth_flat"].get("CLB LUTs") and b.get("CLB LUTs") else "–" for n in vec_h) + " |")
        w("")
        if base:
            w(f"CVE2 reference ({STAGE_LABEL[cfgs[base]['stage']]}): whole design {n0(btop.get('Total LUTs'))} LUTs, {n0(btop.get('FFs'))} FFs, {n0(btop.get('LUTRAMs'))} LUTRAM, {n0(btop.get('RAMB36'))} BRAM36, {n0(btop.get('DSP Blocks'))} DSP. CPU subsystem (scalar CVE2): {n0(bcpu.get('Total LUTs'))} LUTs, {n0(bcpu.get('FFs'))} FFs, {n0(bcpu.get('DSP Blocks'))} DSP.\n")

    # ================================================================ 8. timing
    if routed:
        w("## 8. Timing, post-route\n")
        w(f"**Method for f_max.** The designs were implemented at a {T:.2f} ns ({1000/T:.1f} MHz) constraint. For every setup path inside the system clock domain (the worst path per endpoint, up to 5,000 endpoints), the smallest period the path would allow is T_min = T · (R − slack) / R, where R is the path's timing requirement: R = T for full-cycle paths and R = T/2 for half-cycle paths launched on the opposite clock edge. The estimate is f_max = 1 / max(T_min). Paths with a timing exception (the `set_max_delay` constraints on clock-domain-crossing FIFOs) are excluded. Clock skew and uncertainty are included as computed at the actual constraint. \"Bound complete\" = yes means that no path outside the examined set can have a larger T_min. A run constrained at a higher frequency would place and route differently, so f_max is an estimate, not a guaranteed frequency.\n")
        w("| Metric | " + " | ".join(routed) + " |")
        w("|---|" + "---|" * len(routed))

        def trow(lab, fn):
            w(f"| {lab} | " + " | ".join(fn(cfgs[n]) for n in routed) + " |")

        def cpth(c, key):
            return (c["m"].get("critical_path") or {}).get(key)

        trow("Constraint, system clock", lambda c: f"{c['m']['sys_clock_period_ns']:.2f} ns ({1000/c['m']['sys_clock_period_ns']:.1f} MHz)")
        trow("Worst setup slack, system clock, excluding exceptions (ns)", lambda c: fnum(cpth(c, "slack_ns")))
        trow("Critical-path T_min (ns)", lambda c: fnum((c["m"].get("fmax") or {}).get("tmin_ns")))
        trow("Estimated f_max (MHz)", lambda c: fnum((c["m"].get("fmax") or {}).get("fmax_mhz"), 1))
        trow("Bound complete", lambda c: "yes" if (c["m"].get("fmax") or {}).get("bound_complete") else "no")
        trow("Critical path: data-path delay (ns)", lambda c: fnum(cpth(c, "datapath_delay_ns")))
        trow("Critical path: logic delay / routing delay (ns)", lambda c: f"{fnum(cpth(c, 'logic_delay_ns'))} / {fnum(cpth(c, 'net_delay_ns'))}")
        trow("Critical path: logic levels", lambda c: str(cpth(c, "logic_levels") if cpth(c, "logic_levels") is not None else "–"))
        trow("Critical path: subsystems traversed, in order", lambda c: (cpth(c, "subsystems") or "").replace(" -> ", " → "))
        trow("Worst hold slack, system clock (ns)", lambda c: fnum((c["m"].get("whs_sys") or {}).get("slack_ns")))
        trow("Design-wide WNS / TNS (ns), all clocks (see §8.3)", lambda c: f"{c['ts'].get('WNS','?')} / {c['ts'].get('TNS','?')} ({c['ts'].get('TNS_fail','?')} failing endpoints)")
        w("")
        w("Critical-path start and end registers:\n")
        for n in routed:
            cp = cfgs[n]["m"].get("critical_path") or {}
            w(f"- {n}: `{short(cp.get('startpoint')) or '–'}` → `{short(cp.get('endpoint')) or '–'}`")
        w("")

        w("### 8.1 Worst path per region\n")
        w(f"Each cell gives T_min (implied f_max) and logic levels for the worst path of that class. CPU internal = both registers inside `{CPU}` (which contains ANT-V's vector logic); inbound = start outside, end inside; outbound = start inside, end outside.\n")
        w("| Path class | " + " | ".join(routed) + " |")
        w("|---|" + "---|" * len(routed))

        def pf(p):
            return "–" if not p or not p.get("tmin_ns") else f"{p['tmin_ns']:.2f} ns ({1000/p['tmin_ns']:.1f} MHz), {p['logic_levels']} levels"

        for scope, cls, lab in [("cpu", "internal", "CPU internal"), ("cpu", "inbound", "CPU inbound"),
                                ("cpu", "outbound", "CPU outbound")]:
            w(f"| {lab} | " + " | ".join(pf((cfgs[n]["m"].get("scopes") or {}).get(scope, {}).get(cls)) for n in routed) + " |")
        w("")
        for n in routed:
            p = (cfgs[n]["m"].get("scopes") or {}).get("cpu", {}).get("internal")
            if p:
                w(f"- {n}, worst CPU-internal path: `{short(p.get('startpoint'))}` → `{short(p.get('endpoint'))}`")
        w("")

        no_timing = [n for n in allc if cfgs[n]["stage"] != "route"]
        if no_timing:
            w("### 8.2 Configurations without timing results\n")
            for n in no_timing:
                w(f"- {n}: {status_label(n)} (§1.1, §6).")
            w("")

        fails = {n: [r for r in cfgs[n]["inter"] if r[4] > 0] for n in routed}
        w("### 8.3 Failing inter-clock paths\n")
        if any(fails.values()):
            w("The negative design-wide WNS/TNS comes only from these clock-domain crossings:\n")
            for n, rows in fails.items():
                for r in rows:
                    w(f"- {n}: `{r[0]}` → `{r[1]}`: WNS {r[2]} ns, TNS {r[3]} ns, {r[4]} failing endpoints")
            if all("jtag" in (r[0] + r[1]).lower() for rows in fails.values() for r in rows):
                w("\nThese crossings involve the JTAG clock (10 MHz TCK) of the debug module's clock-domain crossing (`dmi_jtag_i/i_dmi_cdc`). No `set_clock_groups` or `set_false_path` constraint excludes them, so Vivado analyses them as synchronous paths with a very small requirement. They do not affect operation, do not involve the CPU, and are excluded from f_max.\n")
            else:
                w("\nCheck `metrics/timing_summary.rpt` and `metrics/clock_interaction.rpt` of each configuration for the paths involved.\n")
        else:
            w("None.\n")

        # ================================================================ 9. power
        w("## 9. Power (supplementary, low confidence)\n")
        w("| Metric | " + " | ".join(routed) + " |")
        w("|---|" + "---|" * len(routed))
        for key in ["Total On-Chip Power (W)", "Dynamic (W)", "Device Static (W)", "Confidence Level"]:
            w(f"| {key} | " + " | ".join(cfgs[n]["pwr"].get(key, "–") for n in routed) + " |")
        w(f"\n_Vectorless `report_power` at {1000/T:.0f} MHz with default toggle rates. These values do not support energy or power claims; that would need switching activity from simulation (SAIF)._\n")

    # ================================================================ 10. notes
    w("## 10. Notes for interpreting and citing the results\n")
    w("1. **Post-synthesis and post-route numbers are not comparable.** Configurations that did not complete implementation have post-synthesis results only (§1.1); compare them with the others only through the post-synthesis table (§6).")
    w("2. **f_max is a property of the whole SoC.** For each configuration it is set by the slowest path anywhere in the design (§1.2, §8), which is not necessarily in the vector logic. A difference in f_max between configurations means that the SoC's slowest path differs, not necessarily that one datapath is faster.")
    w("3. **Vector register storage is in the SoC SRAM.** ANT-V's 32 × VLEN-bit vector registers are in the shared SoC SRAM (BRAM), which all configurations contain identically, so they add no FPGA area; they reduce the memory available to programs (the 64 KiB `vrf` section, which limits VLEN to 16384 bits).")
    w("4. **Same CPU in all configurations.** All builds use CVE2; the ANT-V configurations add ANT-V's vector extension inside `cpu_subsystem_i`. ΔA with respect to CVE2 therefore isolates the cost of the vector extension, including any change ANT-V makes to the scalar pipeline. The ANT-V configurations differ only in VLEN.")
    w("5. **Post-synthesis counts exclude out-of-context IP.** The SRAM banks (`xilinx_mem_gen_8192`) and the clock wizard are black boxes at synthesis, so post-synthesis BRAM counts do not include the SRAM and SoC LUT/FF counts omit the logic inside them; this applies to all configurations equally (§6).")
    w("6. **Which overhead figure to use.** `ΔA_SoC` and `ΔA_CPU` (§7) are differences between two measured designs. `A_CPU / A_CPU(CVE2)` is the growth of the CPU subsystem. The ANT-V vector blocks are modules ANT-V adds to the core, some of which may replace scalar CVE2 modules, so their sum is not the overhead. Name the metric explicitly when citing one.")
    w("7. f_max values come from one implementation run per design, with default strategies and a relaxed constraint, so they are indicative only.")
    w("8. Area figures are counts of FPGA primitives, not normalized \"equivalent LUTs\". Report memory (LUTRAM, BRAM) and DSPs separately from logic LUTs.")
    w("")
    w("**Not covered by this report** (do not infer these from it): performance (cycles, speed-up) and energy of any workload; f_max from runs constrained for speed or over several seeds; ASIC results; on-board execution of the bitstreams.\n")
    w("## 11. Files\n")
    w("Paths are relative to this report.\n")
    for n in allc:
        w(f"- `{n}/`: `meta.json` (build parameters and status), `metrics/` (all Vivado reports used here, incl. `util_hier_cpu.rpt`), `vivado_reports/` (Vivado's own run reports), `logs/` (build logs), plus the generated RTL packages" + (" and the routed checkpoint and bitstream." if cfgs[n]["stage"] == "route" else "."))
    w("- `results.json`: machine-readable version of §1 and the key numbers of §4–§8.")

    (rd / "REPORT.md").write_text("\n".join(L) + "\n")

    # ================================================================ results.json
    res = {"device": any_m.get("part"), "vivado": any_m.get("vivado_version"),
           "sys_clock_period_ns": T, "sys_clock_constraint_mhz": round(1000 / T, 1) if T else None, "configs": {}}
    for n in allc:
        c = cfgs[n]
        e = {"status": status_label(n), "stage": STAGE_LABEL.get(c["stage"]), "fits_device": not c["overutil"],
             "build_params": c["meta"].get("params"), "source_revision": c["meta"].get("git_rev"),
             "source_has_local_changes": c["meta"].get("git_dirty") == "1",
             "core_v_mini_mcu_pkg": c["pkg"]}
        if c["synth"]:
            e["synthesized"] = {"cve2_top_params": (c["synth"].get("cve2_top") or [None])[0],
                                "antv_modules": [m for m in ANTV_MODULES if m in c["synth"].get("modules", set())]}
        if c["stage"]:
            e["area"] = {"soc": top(n), "cpu_subsystem": blk(n, CPU) or None,
                         "antv_blocks": c["antv"] or None, "antv_blocks_total": c["antv_total"]}
            if n != BASE and same_stage(n):
                e["area"]["delta_vs_cve2"] = {
                    "soc": {key: top(n)[key] - top(base)[key] for key in HCOLS
                            if top(n).get(key) is not None and top(base).get(key) is not None},
                    "cpu_subsystem": {key: blk(n, CPU)[key] - blk(base, CPU)[key] for key in HCOLS
                                      if blk(n, CPU).get(key) is not None and blk(base, CPU).get(key) is not None}}
            if c["stage"] == "synth":
                e["area"]["note"] = "post-synthesis; SRAM (BRAM) and clock-wizard IP are black boxes and not counted"
        if c["synth_flat"]:
            e["area_post_synthesis_flat"] = {key: {"used": u[0], "available": u[1], "util_percent": u[2]} for key, u in c["synth_flat"].items()
                                             if key in ("CLB LUTs", "LUT as Logic", "LUT as Distributed RAM", "CLB Registers", "Block RAM Tile", "DSPs")}
        if c["overutil"]:
            e["placement_overutilization"] = [{"resource": r, "required": a, "available": b} for r, a, b in c["overutil"]]
        if c["stage"] == "route":
            m = c["m"]
            fm, cp = m.get("fmax") or {}, m.get("critical_path") or {}
            e["timing"] = {"fmax_estimate_mhz": round(fm["fmax_mhz"], 2) if fm.get("fmax_mhz") else None,
                           "tmin_ns": round(fm["tmin_ns"], 3) if fm.get("tmin_ns") else None,
                           "setup_slack_at_constraint_ns": cp.get("slack_ns"), "hold_slack_ns": (m.get("whs_sys") or {}).get("slack_ns"),
                           "critical_path_logic_levels": cp.get("logic_levels"),
                           "critical_path_subsystems": cp.get("subsystems"),
                           "worst_paths": {f"{s}_{key}": (round(p["tmin_ns"], 3) if p and p.get("tmin_ns") else None)
                                           for s in ("cpu",) for key, p in (m.get("scopes") or {}).get(s, {}).items() if isinstance(p, (dict, type(None)))}}
            e["n_antv_instances"] = m.get("n_antv_instances")
            e["power_vectorless_low_confidence"] = c["pwr"]
        res["configs"][n] = e
    (rd / "results.json").write_text(json.dumps(res, indent=2) + "\n")
    print(f"Wrote {rd/'REPORT.md'} and {rd/'results.json'}")


if __name__ == "__main__":
    main()
