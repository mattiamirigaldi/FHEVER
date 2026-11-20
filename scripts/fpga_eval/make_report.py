#!/usr/bin/env python3
"""Assemble REPORT.md (and results.json) from the per-configuration results
produced by run_fpga_eval.sh / extract_metrics.tcl.

Usage: make_report.py <results_dir>

Expected layout:
  <results_dir>/<CFG>/meta.json
  <results_dir>/<CFG>/vproc_config.sv            (Vicuna configs only)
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

ORDER = ["LOW", "MEDIUM", "HIGH", "CVE2V"]
HCOLS = ["Total LUTs", "Logic LUTs", "LUTRAMs", "SRLs", "FFs", "RAMB36", "DSP Blocks"]
TOP = "xilinx_core_v_mini_mcu_wrapper"
SUBS = ["cpu_subsystem_i", "v_core", "memory_subsystem_i", "ao_peripheral_subsystem_i",
        "peripheral_subsystem_i", "debug_subsystem_i", "system_bus_i", "(core_v_mini_mcu_i)",
        "pad_control_i", "pad_ring_i", "rstgen_i", "(" + TOP + ")"]
SUB_LABEL = {"v_core": "v_core (Vicuna)",
             "(core_v_mini_mcu_i)": "core_v_mini_mcu_i own logic (Vicuna builds: X-IF issue buffer)",
             "(" + TOP + ")": "FPGA wrapper own logic"}
STAGE_LABEL = {"route": "post-route", "synth": "post-synthesis"}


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


def parse_vproc_config(path):
    txt = Path(path).read_text()
    p = {}
    for m in re.finditer(r"parameter\b[^=;]*?\b(\w+)\s*(?:\[[^\]]*\])?\s*=\s*(.*?);", txt, re.S):
        p[m.group(1)] = " ".join(m.group(2).split())
    pipes = re.findall(r"\* Pipeline (\d+): (\d+) bits wide, contains (.*?)\n//\s+Uses (\d+) (\d+)-bit vreg read ports and write port (\d+)", txt)
    p["_pipelines"] = [{"idx": int(i), "width": int(w), "units": u.strip(), "rd_ports": int(r), "wr_port": int(wp)}
                       for i, w, u, r, _, wp in pipes]
    return p


def sv_int(v):
    m = re.match(r"(\d+)'s?([bdh])([0-9a-fA-F_]+)", v)
    if not m:
        return v
    return int(m.group(3).replace("_", ""), {"b": 2, "d": 10, "h": 16}[m.group(2)])


def parse_synth_params(path):
    """Parameter values Vivado elaborated for key Vicuna modules (one entry per unique parameterization)."""
    if not Path(path).exists():
        return None
    res = {"vproc_core": [], "vproc_pipeline": []}
    cur, params = None, None
    for line in Path(path).read_text(errors="replace").splitlines():
        m = re.search(r"synthesizing module '(\w+)'", line)
        if m and "done synthesizing" not in line:
            if cur in res:
                res[cur].append(params)
            cur, params = re.sub(r"__parameterized\d+$", "", m.group(1)), {}
            continue
        m = re.match(r"\s+Parameter (\w+) bound to: (\S+)", line)
        if m and params is not None:
            params[m.group(1)] = sv_int(m.group(2))
    if cur in res:
        res[cur].append(params)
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


def vicuna_rows(vhier):
    """Simplified Vicuna hierarchy: (path, module, vals, depth), root first."""
    out, seen = [], set()
    for d, p, mod, v in vhier:
        parts = p.split("/")
        while parts and parts[0] == "v_core":
            parts = parts[1:]
        if not parts:
            if "(root)" not in seen:
                seen.add("(root)")
                out.append(("v_core (total)", mod, v, 0))
            continue
        simp = []
        for x in parts:
            x = re.sub(r"^genblk9\[(\d+)\]\.pipe$", r"pipe\1", x)
            if x == "pipeline" or re.fullmatch(r"genblk1\[\d+\]\.unit", x):
                continue
            simp.append(x)
        own = simp and simp[-1].startswith("(")
        if own:
            simp = simp[:-1]
        key = ("/".join(simp) if simp else "v_core") + (" [own logic]" if own else "")
        depth = len(simp) + (1 if own else 0)
        if key in seen:
            if own:   # several own-logic levels collapse onto one path (wrapper + pipeline): add them up
                for row in out:
                    if row[0] == key:
                        for k in HCOLS:
                            row[2][k] = (row[2].get(k) or 0) + (v.get(k) or 0)
            continue
        seen.add(key)
        out.append((key, re.sub(r"__parameterized\d+$", "", mod), dict(v), depth))
    return out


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
            c["vhier"] = parse_hier_util(md / "util_hier_vicuna.rpt")
            c["ts"] = parse_timing_summary(md / "timing_summary.rpt")
            c["inter"] = parse_inter_clock(md / "timing_summary.rpt")
            c["pwr"] = parse_power(md / "power.rpt")
        elif (md / "util_hier_top_SYNTH.rpt").exists():
            c["stage"] = "synth"
            c["hier"] = parse_hier_util(md / "util_hier_top_SYNTH.rpt")
            c["vhier"] = parse_hier_util(md / "util_hier_vicuna_SYNTH.rpt")
        else:
            c["stage"] = None
        synth_rpt = next(iter(sorted((d / "vivado_reports").glob("*_utilization_synth.rpt"))), None) \
            if (d / "vivado_reports").exists() else None
        c["synth_flat"] = parse_flat_util(synth_rpt) if synth_rpt else {}
        c["vcfg"] = parse_vproc_config(d / "vproc_config.sv") if (d / "vproc_config.sv").exists() else None
        c["synth"] = parse_synth_params(d / "logs" / "synth_runme.log")
        c["pkg"] = parse_pkg(d / "core_v_mini_mcu_pkg.sv")
        c["overutil"] = parse_overutil(d / "logs" / "errors.txt")
        tl = md / "toplevel_cells_SYNTH.txt"
        c["toplevel_txt"] = tl.read_text() if tl.exists() else ""
        cfgs[name] = c

    # Synthesis can re-parent logic (DSP-mapped multipliers and their registers)
    # to the top level. Attribute the top-level "own logic" in excess of the
    # wrapper's own logic in the routed builds to Vicuna, if the cell names
    # are Vicuna's (checked in toplevel_cells_SYNTH.txt).
    base_own = None
    for n in ORDER:
        if n in cfgs and cfgs[n]["stage"] == "route":
            base_own = hier_lookup(cfgs[n]["hier"], "(" + TOP + ")")
            break
    for c in cfgs.values():
        c["reparented"] = None
        if c["stage"] != "synth" or not base_own:
            continue
        own = hier_lookup(c["hier"], "(" + TOP + ")") or {}
        extra = {k: max(0, (own.get(k) or 0) - (base_own.get(k) or 0)) for k in HCOLS}
        vic_names = re.search(r"genblk1\[\*\]\.unit|mul_block|result_q", c["toplevel_txt"]) is not None
        if (extra["Total LUTs"] > 50 or extra["DSP Blocks"] > 0) and vic_names:
            c["reparented"] = extra
    return cfgs


# --------------------------------------------------------------------------- report
def main():
    rd = Path(sys.argv[1]).resolve()
    cfgs = load(rd)
    allc = [n for n in ORDER if n in cfgs]
    routed = [n for n in allc if cfgs[n]["stage"] == "route"]
    withhier = [n for n in allc if cfgs[n]["stage"] in ("route", "synth")]
    vic_cfg = [n for n in allc if cfgs[n]["vcfg"]]
    vic_routed = [n for n in routed if n != "CVE2V"]
    any_m = cfgs[routed[0]]["m"] if routed else {}
    T = any_m.get("sys_clock_period_ns")
    dev_luts = next((cfgs[n]["flat"]["CLB LUTs"][1] for n in routed if "CLB LUTs" in cfgs[n]["flat"]), 230400)

    def top(n):
        return hier_lookup(cfgs[n]["hier"], TOP) or {}

    def blk(n, b):
        return hier_lookup(cfgs[n]["hier"], b) or {}

    def vic(n):
        """Vicuna area; for synth-stage results includes logic re-parented to the top level."""
        v = blk(n, "v_core")
        r = cfgs[n].get("reparented")
        if v and r:
            return {k: (v.get(k) or 0) + r[k] for k in HCOLS}
        return v

    reparented_cfgs = [n for n in allc if cfgs[n].get("reparented")]

    def status_label(n):
        s = cfgs[n]["meta"].get("status")
        if s == "OK":
            return "complete (post-route)"
        if s == "SYNTH_ONLY" or cfgs[n]["stage"] == "synth":
            return "post-synthesis only: does not fit the device" if cfgs[n]["overutil"] else "post-synthesis only"
        return "FAILED"

    L = []
    w = L.append

    # ================================================================ header
    w("# FPGA Results: X-HEEP + Vicuna (LOW / MEDIUM / HIGH) vs. X-HEEP + CVE2-V\n")
    w("**How to read this report**\n")
    w("- **Configurations.** `LOW`, `MEDIUM` and `HIGH` are X-HEEP with the CV32E40X core and the Vicuna vector coprocessor (instance `v_core`), in three sizes (§4). `CVE2V` is the baseline: X-HEEP with the CVE2 core extended with vector instructions and no Vicuna.")
    w("- **Result stage.** `LOW`, `MEDIUM` and `CVE2V` were fully implemented. Their numbers are **post-route**: area after placement, timing after routing. `HIGH` does **not fit** the FPGA, so it has only **post-synthesis** area and no timing. Post-synthesis and post-route numbers are not directly comparable. §6 gives a post-synthesis comparison of all four configurations at the same stage.")
    w("- **Units.** Resource counts are absolute numbers of FPGA primitives: LUT = 6-input look-up table, FF = flip-flop, LUTRAM = LUT used as distributed RAM, DSP = DSP48E2 slice, BRAM36 = 36 Kb block RAM. Times are in ns and frequencies in MHz. Percentages say what they are a percentage of.")
    w("- **Notation.** `–` means not applicable or not available. `A_V` = area of the Vicuna instance (`v_core`), `A_SoC` = area of the whole design, `A_CVE2V` = area of the whole CVE2-V design.")
    w("- **Citable numbers** are in §1. All other sections show how they were obtained. The same data is in machine-readable form in `results.json` next to this file.\n")

    # ================================================================ 1. key results
    w("## 1. Key results\n")
    w("### 1.1 Area\n")
    w(f"Device: `{any_m.get('part','xczu7ev-ffvc1156-2-e')}` (AMD Zynq UltraScale+ ZU7EV on the ZCU104 board), with {n0(dev_luts)} LUTs available.\n")
    w("| Config | Stage | Fits device | SoC LUTs | SoC FFs | SoC LUTRAM | SoC DSP | SoC BRAM36 | Vicuna LUTs | Vicuna FFs | Vicuna LUTRAM | Vicuna DSP | Vicuna % of SoC LUTs | CPU subsystem LUTs | CPU subsystem FFs |")
    w("|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for n in allc:
        c = cfgs[n]
        if not c["stage"]:
            w(f"| {n} | – | – | " + " | ".join(["–"] * 12) + " |")
            continue
        t, v, cpu = top(n), vic(n), blk(n, "cpu_subsystem_i")
        fits = "no" if c["overutil"] else "yes"
        bram = n0(t.get('RAMB36')) if c["stage"] == "route" else "– (see note)"
        w(f"| {n} | {STAGE_LABEL[c['stage']]} | {fits} | {n0(t.get('Total LUTs'))} | {n0(t.get('FFs'))} | {n0(t.get('LUTRAMs'))} | {n0(t.get('DSP Blocks'))} | {bram} | "
          f"{n0(v.get('Total LUTs'))} | {n0(v.get('FFs'))} | {n0(v.get('LUTRAMs'))} | {n0(v.get('DSP Blocks'))} | "
          f"{pct(v.get('Total LUTs'), t.get('Total LUTs')) if v else '–'} | {n0(cpu.get('Total LUTs'))} | {n0(cpu.get('FFs'))} |")
    w("")
    w("_CPU subsystem: CV32E40X (scalar) for LOW, MEDIUM and HIGH; CVE2 with its vector extension for CVE2V. CVE2V has no Vicuna._\n")
    if any(cfgs[n]["stage"] == "synth" for n in allc):
        w("_Post-synthesis notes. (a) BRAM: the 16 SRAM banks are a Vivado IP core (`xilinx_mem_gen_8192`) synthesized separately, so post-synthesis reports do not count them. HIGH's generated package has the same SRAM configuration (16 banks, `MEM_SIZE = 0x80000`) as the others, so it is expected to use the same 128 BRAM36 after implementation. This is expected, not measured. (b) SoC LUT/FF counts at this stage also exclude the small amount of logic inside that IP and the clock wizard (the placer counted 249 more logic LUTs for HIGH than the synthesis report). (c) Post-synthesis LUTRAM counts are about twice the post-placement LUTRAM counts (one LUT per `RAMD32` primitive before placement, two per LUT after; §6). So HIGH's LUTRAM figure is not directly comparable with LOW's and MEDIUM's._\n")
    for n in reparented_cfgs:
        r = cfgs[n]["reparented"]
        v0 = blk(n, "v_core")
        w(f"_{n} Vicuna area includes logic that synthesis moved out of the `v_core` hierarchy to the top level: {n0(r['Total LUTs'])} LUTs, {n0(r['FFs'])} FFs, {n0(r['DSP Blocks'])} DSPs (the DSP-mapped multipliers of the `VMUL` unit and their registers; identified by cell name, §7). The `v_core` instance alone reports {n0(v0.get('Total LUTs'))} LUTs, {n0(v0.get('FFs'))} FFs, {n0(v0.get('DSP Blocks'))} DSP._\n")
    if "HIGH" in cfgs and cfgs["HIGH"]["overutil"]:
        ou = "; ".join(f"{r}: requires {n0(a)}, available {n0(b)} ({100*a/b:.0f}%)" for r, a, b in cfgs["HIGH"]["overutil"])
        w(f"HIGH did not fit. Placement stopped on the over-utilization check ({ou}).\n")

    if routed:
        w("### 1.2 Timing (post-route; system clock constrained to "
          f"{T:.2f} ns = {1000/T:.1f} MHz)\n")
        w("| Config | Estimated f_max (MHz) | Critical-path minimum period T_min (ns) | Setup slack at 15 MHz (ns) | Hold slack (ns) | Logic levels | Subsystems on the critical path |")
        w("|---|---|---|---|---|---|---|")
        for n in allc:
            c = cfgs[n]
            if c["stage"] != "route":
                w(f"| {n} | – (not implemented) | – | – | – | – | – |")
                continue
            cp = c["m"]["critical_path"]
            w(f"| {n} | {c['m']['fmax']['fmax_mhz']:.1f} | {c['m']['fmax']['tmin_ns']:.3f} | {cp['slack_ns']:.3f} | {c['m']['whs_sys']['slack_ns']:.3f} | {cp['logic_levels']} | {cp.get('subsystems','').replace(' -> ', ' → ')} |")
        w("")
        w("_f_max is a SoC-level estimate taken from the post-route netlist at the 15 MHz constraint (method in §8). It is set by the slowest register-to-register path in the whole SoC, which is not necessarily inside the vector unit; the last column shows where that path runs. All implemented designs meet setup and hold timing in the system clock domain at 15 MHz. The design-wide timing summary still reports failures, but only on the unconstrained JTAG clock crossings (§8.3)._\n")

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
    w("LOW, MEDIUM and HIGH were built from the `feat-vicuna` working tree. The Vicuna integration in `core_v_mini_mcu.sv.tpl` is not committed yet; the full diff is saved as `main_tree_vs_<rev>.patch` in the results folder. CVE2V was built in a separate git worktree at commit `25e4369`, the tip of branch `tmp-vectorized-seal`.\n")

    # ================================================================ 3. setup
    w("## 3. Experimental setup\n")
    pk = cfgs[allc[0]]["pkg"] if allc else {}
    w(f"- **Tool:** AMD Vivado {any_m.get('vivado_version','2022.2')}. The project is generated by FuseSoC (`make vivado-fpga FPGA_BOARD=zcu104`) and uses the default synthesis and implementation strategies (`Vivado Synthesis Defaults`, `Vivado Implementation Defaults`), with no design-specific directives.")
    w(f"- **Device:** `{any_m.get('part','xczu7ev-ffvc1156-2-e')}`, an AMD Zynq UltraScale+ MPSoC ZU7EV, speed grade -2, on the ZCU104 board. Only the programmable logic is used.")
    if T:
        w(f"- **Clock constraint:** the system clock is generated by an MMCM (`{any_m.get('sys_clock')}`) with a period of {T:.3f} ns ({1000/T:.2f} MHz). The JTAG (10 MHz) and SPI-slave (62.5 MHz) clocks are also constrained.")
    w(f"- **SoC:** X-HEEP (`configs/seal_embedded.hjson`) with {pk.get('NUM_BANKS','?')} SRAM banks and `MEM_SIZE = {pk.get('MEM_SIZE','?')}` (512 KiB) of on-chip SRAM, implemented as 128 BRAM36. The bus is one-to-M, and the peripheral set is the standard X-HEEP one. This configuration is the same in all four builds. Because CVE2V comes from a different source revision, the shared subsystems still differ slightly between builds (under 0.5% in LUTs, e.g. `ao_peripheral_subsystem_i` 11,984 vs 12,038; §7).")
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

    if vic_cfg:
        w("### 4.2 Vicuna parameters\n")
        w("The first four rows are the inputs to `make config-vicuna`. The remaining rows are copied from the generated `vproc_config.sv` package that was synthesized, plus the parameters set on the `vproc_core` instance in `core_v_mini_mcu.sv.tpl`. Vicuna units: VLSU = load/store, VALU = integer ALU, VMUL = multiplier, VSLD = slide, VELEM = element/permutation.\n")
        w("| Parameter | " + " | ".join(vic_cfg) + " |")
        w("|---|" + "---|" * len(vic_cfg))

        def row(label, fn):
            w(f"| {label} | " + " | ".join(str(fn(cfgs[n])) for n in vic_cfg) + " |")

        vc = lambda c, k: c["vcfg"].get(k, "?")
        row("`VPROC_CONFIG` (preset)", lambda c: f"`{c['meta']['params'].get('VPROC_CONFIG','')}`")
        row("`VREG_W` (input)", lambda c: c["meta"]["params"].get("VREG_W", ""))
        row("`VMEM_W` (input)", lambda c: c["meta"]["params"].get("VMEM_W", "32 (default)"))
        row("`VPORT_POLICY` (input)", lambda c: f"`{c['meta']['params'].get('VPORT_POLICY','')}`")
        row("Vector register length VLEN = `VREG_W` (bits)", lambda c: vc(c, "VREG_W"))
        row("Vector register file size (32 × VLEN, bits)", lambda c: f"{32*int(vc(c,'VREG_W')):,}" if str(vc(c, 'VREG_W')).isdigit() else "?")
        row("`VREG_TYPE`", lambda c: vc(c, "VREG_TYPE"))
        row("Register-file read ports (`VPORT_RD_CNT`)", lambda c: vc(c, "VPORT_RD_CNT"))
        row("Register-file write ports (`VPORT_WR_CNT`)", lambda c: vc(c, "VPORT_WR_CNT"))
        row("Number of pipelines (`PIPE_CNT`)", lambda c: vc(c, "PIPE_CNT"))
        row("Pipeline datapath widths, bits (`PIPE_W`)", lambda c: f"`{vc(c,'PIPE_W')}`")
        row("Units per pipeline",
            lambda c: "<br>".join(f"pipe{p['idx']}: {p['units']}" for p in c["vcfg"]["_pipelines"]))
        row("Read ports / write port per pipeline",
            lambda c: "<br>".join(f"pipe{p['idx']}: {p['rd_ports']} read, write port {p['wr_port']}" for p in c["vcfg"]["_pipelines"]))
        row("`PIPE_VPORT_CNT`", lambda c: f"`{vc(c,'PIPE_VPORT_CNT')}`")
        row("`PIPE_VPORT_IDX`", lambda c: f"`{vc(c,'PIPE_VPORT_IDX')}`")
        row("`PIPE_VPORT_WR`", lambda c: f"`{vc(c,'PIPE_VPORT_WR')}`")
        row("`VLSU_QUEUE_SZ`", lambda c: vc(c, "VLSU_QUEUE_SZ"))
        row("`VLSU_FLAGS`", lambda c: f"`{vc(c,'VLSU_FLAGS')}`")
        row("`MUL_TYPE`", lambda c: f"`{vc(c,'MUL_TYPE')}`")
        row("`INSTR_QUEUE_SZ`", lambda c: vc(c, "INSTR_QUEUE_SZ"))
        row("`BUF_FLAGS`", lambda c: "`" + vc(c, "BUF_FLAGS").replace("|", "\\|") + "`")
        row("Memory interface `XIF_MEM_W` (bits) / `XIF_ID_W`", lambda c: "32 / 4")
        row("Host CPU / X-IF", lambda c: "CV32E40X, `X_EXT=1`")
        w("")

        w("**Cross-check against synthesis.** Parameter values Vivado reports elaborating (`Parameter … bound to` in the synthesis log), one line per distinct pipeline parameterization. `UNITS` is a bit mask written MSB→LSB as VELEM, VSLD, VMUL, VALU, VLSU. `MAX_OP_W` is the pipeline operand width in bits.\n")
        w("| Config | `vproc_core.XIF_MEM_W` | Pipelines as synthesized |")
        w("|---|---|---|")
        for n in vic_cfg:
            s = cfgs[n]["synth"] or {}
            core = (s.get("vproc_core") or [{}])[0]
            pls = s.get("vproc_pipeline") or []
            desc = "<br>".join(
                f"VREG_W={p.get('VREG_W')}, UNITS={p.get('UNITS'):05b}, MAX_OP_W={p.get('MAX_OP_W')}, VPORT_CNT={p.get('VPORT_CNT')}"
                for p in pls if isinstance(p.get("UNITS"), int))
            w(f"| {n} | {core.get('XIF_MEM_W','?')} | {desc or '?'} |")
        w("")

    if "CVE2V" in cfgs:
        c = cfgs["CVE2V"]
        w("### 4.3 CVE2-V baseline parameters\n")
        w(f"- Source: commit `{c['meta'].get('git_rev','?')}`, the tip of branch `tmp-vectorized-seal`. It is the last revision that contains the vector-extended CVE2 (`cve2_xif_wrapper`, `RV32VX`), which commit `737bf9b` (\"reverted back cve2\") later removed. This revision contains no Vicuna RTL, and the routed netlist contains no Vicuna cells (checked).")
        w(f"- `CpuType = {c['pkg'].get('CpuType','?')}`, `RV32VX = {c['pkg'].get('RV32VX','?')}`, `VLEN = {c['pkg'].get('VLEN','?')}` bits.")
        w("- CVE2-V keeps its vector registers **in the SoC SRAM** (memory-mapped at `VRF_START_ADDR = 0x70000`), so it has no dedicated register-file logic; that storage is part of the 128 BRAM36 that all four designs share. Vicuna has a dedicated 32 × VLEN register file in LUTRAM.\n")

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
        w("Vivado's post-synthesis utilization report (`*_utilization_synth.rpt`) for the whole design. This is the only stage reached by **all four** configurations, so use this table to compare HIGH with the others. Post-synthesis counts are estimates: they do not include LUT combining or placement optimizations, so they differ slightly from the post-route counts in §5. Percentages are of device capacity; a value above 100% means the design does not fit.\n")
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
        w("_BRAM36 is 0 for every configuration because the SRAM banks (`xilinx_mem_gen_8192` IP, 16 instances) and the clock wizard are synthesized separately and appear as black boxes in this report; after implementation each design uses 128 BRAM36 for the SRAM (§5). The LUT/FF counts here likewise exclude the small amount of logic inside those IP cores, for all four configurations equally._\n")
        if "HIGH" in cfgs and cfgs["HIGH"]["overutil"]:
            w("**Why HIGH does not fit.** Placement stopped on the over-utilization check:\n")
            for r, a, b in cfgs["HIGH"]["overutil"]:
                w(f"- {r}: requires {n0(a)}, available {n0(b)} ({100*a/b:.1f}% of the device)")
            hv = vicuna_rows(cfgs["HIGH"]["vhier"]) if cfgs["HIGH"].get("vhier") else []
            rf = next((v for k, m, v, d in hv if k == "vregfile"), None)
            w("")
            if rf and cfgs["HIGH"]["vcfg"]:
                vcf = cfgs["HIGH"]["vcfg"]
                w(f"The deciding overflow is **logic LUTs** (134% of the device). It comes mainly from the wide pipelines: "
                  + ", ".join(f"pipe{p['idx']} is {p['width']} bits wide ({p['units']})" for p in vcf["_pipelines"] if p["width"] > 32)
                  + f", against 32 bits in LOW and 32 and 128 bits in MEDIUM. In HIGH, pipe1 alone takes about 148k LUTs, of which the 2048-bit ALU is about 99k (§7.3). "
                  f"The vector register file adds {n0(rf.get('LUTRAMs'))} post-synthesis LUTRAM: Vivado's RAM-inference table lists 12 instances of 32 × {vcf.get('VREG_W')} bits (`VREG_TYPE = VREG_GENERIC`, {vcf.get('VPORT_RD_CNT')} read and {vcf.get('VPORT_WR_CNT')} write ports), each built from {vcf.get('VREG_W')} `RAM32X1D` (two `RAMD32` primitives each). "
                  "Post-synthesis reports count one LUT per `RAMD32`; placement packs two `RAMD32` into one LUT. LOW and MEDIUM show exactly this 2:1 ratio (384 → 192 and 3,072 → 1,536). HIGH's register file would therefore need about "
                  f"{n0((rf.get('LUTRAMs') or 0)/2)} LUTRAM after placement (an estimate; HIGH was not placed), well within the 101,760 LUTRAM-capable LUTs. The register file does not, by itself, prevent the fit.\n")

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
            if s == "(" + TOP + ")" and c.get("reparented"):
                v = {k: (v.get(k) or 0) - c["reparented"][k] for k in HCOLS}
                label += " (excluding the re-parented Vicuna logic listed below)"
            w(f"| {label} | " + " | ".join(n0(v.get(k)) for k in HCOLS)
              + f" | {pct(v.get('Total LUTs'), t.get('Total LUTs'))} | {pct(v.get('FFs'), t.get('FFs'))} |")
        if c.get("reparented"):
            for label, v in [("Vicuna logic re-parented to top level by synthesis", c["reparented"]), ("Vicuna total (v_core + re-parented)", vic(n))]:
                w(f"| {label} | " + " | ".join(n0(v.get(k)) for k in HCOLS)
                  + f" | {pct(v.get('Total LUTs'), t.get('Total LUTs'))} | {pct(v.get('FFs'), t.get('FFs'))} |")
        w("")
        if c.get("reparented"):
            w(f"_Synthesis moved part of Vicuna's multiplier logic out of the `v_core` hierarchy to the top level of the design. The top level's own logic is {n0((hier_lookup(c['hier'], '(' + TOP + ')') or {}).get('Total LUTs'))} LUTs here, against 2 LUTs and 27 FFs (an LED counter) in the routed designs. The excess cells are named `genblk1[*].unit`, `genblk5[*].mul_block` and `result_q[*]`, which are Vicuna's unit, multiplier and result-register names (`result_q` exists only in Vicuna's RTL). They are therefore attributed to Vicuna. The list of top-level cells is in `{n}/metrics/toplevel_cells_SYNTH.txt`._\n")
        if c.get("vhier"):
            rows = vicuna_rows(c["vhier"])
            vt = rows[0][2]
            w(f"Vicuna internal breakdown for {n}. Paths are relative to `v_core`: `pipeN` is vector pipeline N; `unpack` reads operands from the register file; `unit_mux` contains the functional units (`lsu`, `alu`, `mul`, `sld`, `elem`); `pack` writes results back; `[own logic]` is logic not inside any child block. Shown: blocks down to the functional units, except blocks with less than 0.5% of Vicuna's LUTs and FFs.\n")
            w("| Block (path in v_core) | Module | " + " | ".join(HCOLS) + " | % of v_core LUTs |")
            w("|---|---|" + "---|" * (len(HCOLS) + 1))
            for key, mod, v, d in rows:
                if d > 3:
                    continue
                big = (v.get("Total LUTs") or 0) >= 0.005 * vt["Total LUTs"] or (v.get("FFs") or 0) >= 0.005 * vt["FFs"]
                is_unit = re.fullmatch(r"vproc_(lsu|alu|mul|sld|elem)", mod) is not None
                if d > 0 and not big and not is_unit:
                    continue
                w(f"| {key} | {mod} | " + " | ".join(n0(v.get(k)) for k in HCOLS) + f" | {pct(v.get('Total LUTs'), vt['Total LUTs'])} |")
            if c.get("reparented"):
                r = c["reparented"]
                w(f"| (VMUL multipliers re-parented to top level; not included in v_core (total)) | – | " + " | ".join(n0(r.get(k)) for k in HCOLS) + " | – |")
            w("")

    # ================================================================ overhead
    vic_any = [n for n in withhier if n != "CVE2V" and blk(n, "v_core")]
    if vic_any:
        w(f"### 7.{len(withhier)+1} Vicuna overhead summary\n")
        base = "CVE2V" if "CVE2V" in routed else None
        btop = top(base) if base else None
        w("Definitions: `A_V` = Vicuna instance (`v_core`), plus, for post-synthesis results, the Vicuna logic re-parented to the top level (§7); `A_SoC` = whole design; `A_SoC − A_V` = the same SoC with Vicuna's instance subtracted (the X-IF glue logic in `core_v_mini_mcu` and the CV32E40X X-IF logic remain); `A_CVE2V` = whole CVE2-V design (post-route). HIGH values are post-synthesis; for HIGH, compare with CVE2V only through the last row, where both are post-synthesis.\n")
        w("| Metric | " + " | ".join(f"{n} ({STAGE_LABEL[cfgs[n]['stage']]})" for n in vic_any) + " |")
        w("|---|" + "---|" * len(vic_any))
        for k, lab in [("Total LUTs", "LUT"), ("FFs", "FF"), ("LUTRAMs", "LUTRAM"), ("DSP Blocks", "DSP"), ("RAMB36", "BRAM36")]:
            av = [vic(n).get(k) for n in vic_any]
            sv = [top(n).get(k) for n in vic_any]
            w(f"| A_V, {lab} | " + " | ".join(n0(a) for a in av) + " |")
            w(f"| A_V / A_SoC, {lab} | " + " | ".join(pct(a, s) for a, s in zip(av, sv)) + " |")
            if k in ("Total LUTs", "FFs"):
                w(f"| A_V / (A_SoC − A_V), {lab} | " + " | ".join(pct(a, (s - a) if None not in (a, s) else None) for a, s in zip(av, sv)) + " |")
                if btop and btop.get(k):
                    w(f"| A_SoC / A_CVE2V, {lab} (post-route) | " + " | ".join(
                        f"{s / btop[k]:.2f}×" if cfgs[n]["stage"] == "route" else "– (different stages; see post-synthesis row)"
                        for n, s in zip(vic_any, sv)) + " |")
        if "CVE2V" in synth_all:
            b = cfgs["CVE2V"]["synth_flat"]
            w("| A_SoC / A_CVE2V, LUT, both post-synthesis | " + " | ".join(
                f"{cfgs[n]['synth_flat']['CLB LUTs'][0] / b['CLB LUTs'][0]:.2f}×" if cfgs[n]["synth_flat"].get("CLB LUTs") else "–" for n in vic_any) + " |")
        w("")
        if btop:
            bc = blk(base, "cpu_subsystem_i")
            w(f"CVE2-V reference (post-route): whole design {n0(btop.get('Total LUTs'))} LUTs, {n0(btop.get('FFs'))} FFs, {n0(btop.get('LUTRAMs'))} LUTRAM, {n0(btop.get('RAMB36'))} BRAM36, {n0(btop.get('DSP Blocks'))} DSP. CPU subsystem (CVE2 with vector extension): {n0(bc.get('Total LUTs'))} LUTs, {n0(bc.get('FFs'))} FFs, {n0(bc.get('DSP Blocks'))} DSP.\n")

    # ================================================================ 8. timing
    if routed:
        w("## 8. Timing, post-route\n")
        w(f"**Method for f_max.** The designs were implemented at a {T:.2f} ns ({1000/T:.1f} MHz) constraint. For every setup path inside the system clock domain (the worst path per endpoint, up to 5,000 endpoints), the smallest period the path would allow is T_min = T · (R − slack) / R, where R is the path's timing requirement: R = T for full-cycle paths and R = T/2 for half-cycle paths launched on the opposite clock edge. The estimate is f_max = 1 / max(T_min). Paths with a timing exception (the `set_max_delay` constraints on clock-domain-crossing FIFOs) are excluded. Clock skew and uncertainty are included as computed at the actual constraint. \"Bound complete\" = yes means that no path outside the examined set can have a larger T_min. A run constrained at a higher frequency would place and route differently, so f_max is an estimate, not a guaranteed frequency.\n")
        w("| Metric | " + " | ".join(routed) + " |")
        w("|---|" + "---|" * len(routed))

        def trow(lab, fn):
            w(f"| {lab} | " + " | ".join(fn(cfgs[n]) for n in routed) + " |")

        trow("Constraint, system clock", lambda c: f"{c['m']['sys_clock_period_ns']:.2f} ns ({1000/c['m']['sys_clock_period_ns']:.1f} MHz)")
        trow("Worst setup slack, system clock, excluding exceptions (ns)", lambda c: f"{c['m']['critical_path']['slack_ns']:.3f}")
        trow("Critical-path T_min (ns)", lambda c: f"{c['m']['fmax']['tmin_ns']:.3f}")
        trow("Estimated f_max (MHz)", lambda c: f"{c['m']['fmax']['fmax_mhz']:.1f}")
        trow("Bound complete", lambda c: "yes" if c["m"]["fmax"]["bound_complete"] else "no")
        trow("Critical path: data-path delay (ns)", lambda c: f"{c['m']['critical_path']['datapath_delay_ns']:.3f}")
        trow("Critical path: logic delay / routing delay (ns)", lambda c: f"{c['m']['critical_path']['logic_delay_ns']:.3f} / {c['m']['critical_path']['net_delay_ns']:.3f}")
        trow("Critical path: logic levels", lambda c: str(c["m"]["critical_path"]["logic_levels"]))
        trow("Critical path: subsystems traversed, in order", lambda c: c["m"]["critical_path"].get("subsystems", "").replace(" -> ", " → "))
        trow("Worst hold slack, system clock (ns)", lambda c: f"{c['m']['whs_sys']['slack_ns']:.3f}")
        trow("Design-wide WNS / TNS (ns), all clocks (see §8.3)", lambda c: f"{c['ts'].get('WNS','?')} / {c['ts'].get('TNS','?')} ({c['ts'].get('TNS_fail','?')} failing endpoints)")
        w("")
        w("Critical-path start and end registers:\n")
        for n in routed:
            cp = cfgs[n]["m"]["critical_path"]
            w(f"- {n}: `{short(cp['startpoint'])}` → `{short(cp['endpoint'])}`")
        w("")

        w("### 8.1 Worst path per region\n")
        w("Each cell gives T_min (implied f_max) and logic levels for the worst path of that class. Vicuna internal = both registers inside `v_core`; inbound = start outside, end inside; outbound = start inside, end outside. CPU rows use the same definitions with `cpu_subsystem_i`.\n")
        w("| Path class | " + " | ".join(routed) + " |")
        w("|---|" + "---|" * len(routed))

        def pf(p):
            return "–" if not p else f"{p['tmin_ns']:.2f} ns ({1000/p['tmin_ns']:.1f} MHz), {p['logic_levels']} levels"

        for scope, cls, lab in [("vicuna", "internal", "Vicuna internal"), ("vicuna", "inbound", "Vicuna inbound"),
                                ("vicuna", "outbound", "Vicuna outbound"), ("cpu", "internal", "CPU internal"),
                                ("cpu", "inbound", "CPU inbound"), ("cpu", "outbound", "CPU outbound")]:
            w(f"| {lab} | " + " | ".join(pf(cfgs[n]["m"]["scopes"].get(scope, {}).get(cls)) for n in routed) + " |")
        w("")
        for n in vic_routed:
            p = cfgs[n]["m"]["scopes"].get("vicuna", {}).get("internal")
            if p:
                w(f"- {n}, worst Vicuna-internal path: `{short(p['startpoint'])}` → `{short(p['endpoint'])}`")
        w("")

        w("### 8.2 HIGH\n")
        w("No timing results: HIGH was not placed or routed because it does not fit the device (§6).\n")

        fails = {n: [r for r in cfgs[n]["inter"] if r[4] > 0] for n in routed}
        w("### 8.3 Failing inter-clock paths (not functional)\n")
        if any(fails.values()):
            w("The negative design-wide WNS/TNS comes only from these clock-domain crossings:\n")
            for n, rows in fails.items():
                for r in rows:
                    w(f"- {n}: `{r[0]}` → `{r[1]}`: WNS {r[2]} ns, TNS {r[3]} ns, {r[4]} failing endpoints")
            w("\nThese paths are in the JTAG debug module's clock-domain crossing (`dmi_jtag_i/i_dmi_cdc`), clocked by the 10 MHz JTAG TCK. No `set_clock_groups` or `set_false_path` constraint excludes them, so Vivado analyses them as synchronous paths with a 0.02 ns requirement. They do not affect operation, do not involve Vicuna or the CPU, and are excluded from f_max.\n")
        else:
            w("None.\n")

        # ================================================================ 9. power
        w("## 9. Power (supplementary, low confidence)\n")
        w("| Metric | " + " | ".join(routed) + " |")
        w("|---|" + "---|" * len(routed))
        for k in ["Total On-Chip Power (W)", "Dynamic (W)", "Device Static (W)", "Confidence Level"]:
            w(f"| {k} | " + " | ".join(cfgs[n]["pwr"].get(k, "–") for n in routed) + " |")
        w("\n_Vectorless `report_power` at 15 MHz with default toggle rates; Vivado rates the confidence as Low. These values do not support energy or power claims; that would need switching activity from simulation (SAIF)._\n")

    # ================================================================ 10. notes
    w("## 10. Notes for interpreting and citing the results\n")
    w("1. **HIGH uses `VMEM_W=32`, not the requested 512.** `vproc_core` requires the load/store pipeline to be as wide as its memory interface (`XIF_MEM_W`), and `XIF_MEM_W` is fixed to 32 bits in `core_v_mini_mcu.sv.tpl` because the X-HEEP data bus is 32 bits wide; with `VMEM_W=512` elaboration stops with `$fatal`. VLEN (4096), the preset (`triple`) and `VPORT_POLICY` are as requested.")
    w("2. **HIGH has post-synthesis results only.** Do not report post-route area, f_max or power for HIGH. Compare HIGH with the other configurations only through the post-synthesis table (§6).")
    w("3. **f_max is a property of the whole SoC.** For each configuration it is set by the slowest path anywhere in the design (§1.2, §8). In LOW and MEDIUM that path ends in Vicuna's instruction-issue logic after passing through the bus and the CPU. In CVE2V it runs from the peripheral bus through the CPU into an SRAM bank. A higher f_max for a Vicuna configuration than for CVE2V therefore does not mean that Vicuna is a faster datapath; it means that the SoC's slowest path differs.")
    w("4. **Register-file storage differs between the two architectures.** Vicuna's vector registers are in dedicated LUTRAM, counted in its area. CVE2-V's vector registers are in the shared SoC SRAM (BRAM), which all configurations contain identically, so they add no area to CVE2V.")
    w("5. **The CPU differs between the two architectures.** LOW, MEDIUM and HIGH use the scalar CV32E40X plus Vicuna. CVE2V uses CVE2, whose vector extension is inside `cpu_subsystem_i`. Comparisons of whole designs (`A_SoC / A_CVE2V`) therefore include the CPU difference.")
    w("6. `TARGET_TECH` is not read by the Makefile or by the `vproc_config` generator, so it has no effect on these FPGA builds.")
    w("7. `make mcu-gen` re-runs `config-vicuna`. The build script passes the Vicuna parameters to both commands, and checks the generated package before and after the Vivado build and against the synthesis log (§4.2).")
    w("8. **Post-synthesis counts exclude out-of-context IP.** The SRAM banks (`xilinx_mem_gen_8192`) and the clock wizard are black boxes at synthesis, so post-synthesis BRAM counts are 0 and SoC LUT/FF counts omit the logic inside them; this applies to all four configurations equally (§6).")
    w("9. **HIGH Vicuna area includes logic re-parented by synthesis** (§7). Using only the `v_core` row would undercount Vicuna's DSPs (1 instead of 257) and part of its LUTs and FFs.")
    w("10. **Limits of the Vicuna vs. CVE2-V comparison.** (a) VLEN differs: CVE2-V uses 2048 bits, Vicuna 64, 512 or 4096; there is no Vicuna build at VLEN = 2048. (b) CVE2-V's vector registers (32 × 2048 bits = 8 KiB) occupy part of the 512 KiB SoC SRAM, which costs no extra area here but reduces the memory available to programs; Vicuna's register file is dedicated logic. (c) The host CPUs differ (CV32E40X vs CVE2), and there is no scalar-only build of either, so neither vector unit's cost is isolated against its own scalar core. (d) LOW → MEDIUM → HIGH changes VLEN, number of pipelines, pipeline widths and `VPORT_POLICY` together, so it is not a single-parameter sweep.")
    w("11. **Which overhead figure to use.** `A_V / A_SoC` (Vicuna's share of the SoC) is measured directly. `A_V / (A_SoC − A_V)` is the increase over the same SoC without Vicuna; it is derived by subtraction and keeps the X-IF issue buffer (§7). `A_SoC / A_CVE2V` compares two different architectures (see note 10). Name the metric explicitly when citing one.")
    w("12. f_max values come from one implementation run per design, with default strategies and a relaxed constraint, so they are indicative only. Their critical paths are over 80% routing delay. LOW's critical path ends on a register's synchronous reset pin (`/R`) inside `v_core`.")
    w("13. Area figures are counts of FPGA primitives, not normalized \"equivalent LUTs\". Report memory (LUTRAM, BRAM) and DSPs separately from logic LUTs.")
    w("")
    w("**Not covered by this report** (do not infer these from it): performance (cycles, speed-up) and energy of any workload; f_max from runs constrained for speed or over several seeds; post-route results for HIGH; ASIC results; on-board execution of the bitstreams.\n")
    w("## 11. Files\n")
    w("Paths are relative to this report.\n")
    for n in allc:
        w(f"- `{n}/`: `meta.json` (build parameters and status), `metrics/` (all Vivado reports used here), `vivado_reports/` (Vivado's own run reports), `logs/` (build logs), plus the generated RTL packages" + (" and the routed checkpoint and bitstream." if cfgs[n]["stage"] == "route" else "."))
    w("- `results.json`: machine-readable version of §1 and the key numbers of §4–§8.")

    (rd / "REPORT.md").write_text("\n".join(L) + "\n")

    # ================================================================ results.json
    res = {"device": any_m.get("part"), "vivado": any_m.get("vivado_version"),
           "sys_clock_period_ns": T, "sys_clock_constraint_mhz": round(1000 / T, 1) if T else None, "configs": {}}
    for n in allc:
        c = cfgs[n]
        e = {"status": status_label(n), "stage": STAGE_LABEL.get(c["stage"]), "fits_device": not c["overutil"],
             "build_params": c["meta"].get("params"), "source_revision": c["meta"].get("git_rev"),
             "source_has_local_changes": c["meta"].get("git_dirty") == "1"}
        if c["vcfg"]:
            v = c["vcfg"]
            e["vicuna_config"] = {k: v.get(k) for k in ["VREG_W", "VREG_TYPE", "VPORT_RD_CNT", "VPORT_WR_CNT", "PIPE_CNT", "PIPE_W",
                                                       "PIPE_VPORT_CNT", "PIPE_VPORT_IDX", "PIPE_VPORT_WR", "VLSU_QUEUE_SZ", "MUL_TYPE", "INSTR_QUEUE_SZ"]}
            e["vicuna_config"]["pipelines"] = v["_pipelines"]
            e["vicuna_config"]["XIF_MEM_W"] = 32
        if n == "CVE2V":
            e["cve2v_config"] = c["pkg"]
        if c["stage"]:
            e["area"] = {"soc": top(n), "vicuna": vic(n) or None, "cpu_subsystem": blk(n, "cpu_subsystem_i") or None}
            if c.get("reparented"):
                e["area"]["vicuna_v_core_instance_only"] = blk(n, "v_core")
                e["area"]["vicuna_reparented_to_top_level"] = c["reparented"]
            if c["stage"] == "synth":
                e["area"]["note"] = "post-synthesis; SRAM (128 BRAM36) and clock-wizard IP are black boxes and not counted"
        if c["synth_flat"]:
            e["area_post_synthesis_flat"] = {k: {"used": u[0], "available": u[1], "util_percent": u[2]} for k, u in c["synth_flat"].items()
                                             if k in ("CLB LUTs", "LUT as Logic", "LUT as Distributed RAM", "CLB Registers", "Block RAM Tile", "DSPs")}
        if c["overutil"]:
            e["placement_overutilization"] = [{"resource": r, "required": a, "available": b} for r, a, b in c["overutil"]]
        if c["stage"] == "route":
            m = c["m"]
            e["timing"] = {"fmax_estimate_mhz": round(m["fmax"]["fmax_mhz"], 2), "tmin_ns": round(m["fmax"]["tmin_ns"], 3),
                           "setup_slack_at_constraint_ns": m["critical_path"]["slack_ns"], "hold_slack_ns": m["whs_sys"]["slack_ns"],
                           "critical_path_logic_levels": m["critical_path"]["logic_levels"],
                           "critical_path_subsystems": m["critical_path"].get("subsystems"),
                           "worst_paths": {f"{s}_{k}": (round(p["tmin_ns"], 3) if p else None)
                                           for s in ("vicuna", "cpu") for k, p in m["scopes"].get(s, {}).items() if isinstance(p, (dict, type(None)))}}
            e["power_vectorless_low_confidence"] = c["pwr"]
        res["configs"][n] = e
    (rd / "results.json").write_text(json.dumps(res, indent=2) + "\n")
    print(f"Wrote {rd/'REPORT.md'} and {rd/'results.json'}")


if __name__ == "__main__":
    main()
