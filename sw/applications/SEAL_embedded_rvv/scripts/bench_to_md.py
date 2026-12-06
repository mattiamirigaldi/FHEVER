#!/usr/bin/env python3
"""Turn SEAL_embedded_rvv UART logs into a markdown results table.

Each log is the UART output of one run (one bitstream / hardware configuration).
The configuration is identified by the VLEN printed in every RES line.

Usage:
    bench_to_md.py vlen2048.log vlen4096.log              # table to stdout
    bench_to_md.py *.log --update ../README.md            # rewrite README section
    bench_to_md.py run.log --label 1024=VLEN1024          # name of a custom VLEN

RES line format (see bench.h):
    RES,<vlen>,<lmul>,<group>,<name>,<n>,<scalar_cyc>,<rvv_cyc>,
        <scalar_instret>,<rvv_instret>,<scalar_spread>,<rvv_spread>,<status>
MEM lines (NTT memory, see bench_report_mem in bench.c) give a memory table;
with --elf, the code size of each NTT is added from the firmware ELF(s):
    bench_to_md.py *.log --elf results/*/*/main.elf
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from collections import OrderedDict

DEFAULT_LABELS = {2048: "VLEN2048", 4096: "VLEN4096"}
BEGIN = "<!-- BENCH_RESULTS_BEGIN -->"
END = "<!-- BENCH_RESULTS_END -->"

GROUP_TITLES = OrderedDict(
    [
        ("kernel", "Kernels (one call, first prime)"),
        ("ntt", "NTT variants (kernels/ntt/) vs the library's fast scalar NTT (one call, first prime)"),
        ("sym_total", "ckks_encode_encrypt_sym: whole function (all primes)"),
        ("sym_step", "ckks_encode_encrypt_sym: per step (summed over primes)"),
        ("asym_total", "ckks_encode_encrypt_asym: whole function (all primes)"),
        ("asym_step", "ckks_encode_encrypt_asym: per step (summed over primes)"),
        ("setup", "One-time setup of the RVV NTT (per prime, not in the totals)"),
        ("encode", "Encoding (floating point, not vectorized)"),
    ]
)


def parse(paths):
    """Returns {(vlen, lmul): {"rows": {(group, name, n): dict}}}: one run (one
    table column) per hardware configuration and LMUL."""
    runs = OrderedDict()
    for path in paths:
        with open(path, errors="replace") as f:
            for line in f:
                line = line.strip()
                m = re.search(r"RES,(.*)$", line)
                if not m:
                    continue
                fields = m.group(1).split(",")
                if len(fields) != 12:
                    print(f"warning: {path}: malformed line: {line}", file=sys.stderr)
                    continue
                vlen, lmul, group, name, n = fields[0:5]
                sc, rc, si, ri, ss, rs = (int(x) for x in fields[5:11])
                status = fields[11]
                run = runs.setdefault((int(vlen), int(lmul)), {"rows": OrderedDict()})
                run["rows"][(group, name, int(n))] = dict(
                    sc=sc, rc=rc, si=si, ri=ri, ss=ss, rs=rs, status=status
                )
    return runs


# NTT variants of the memory table: (MEM name, label, NTT code symbols,
# table-generation code symbols)
NTT_VARIANTS = [
    ("ntt_oneshot", "Scalar CT, one-shot (library default)", ["ntt_inpl", "ntt_non_lazy_inpl"],
     ["ntt_roots_initialize", "get_ntt_root"]),
    ("ntt_fast", "Scalar CT, fast mode (lazy Harvey)", ["ref_ntt_fast_inpl"], []),
    ("rvv_ntt_ct", "Vector CT (`ct`)", ["rvv_ntt_ct_inpl"],
     ["ntt_roots_initialize", "get_ntt_root"]),
    ("rvv_ntt", "Vector KL + Shoup (`rvv_ntt_inpl`, before kernels/ntt/)", ["rvv_ntt_inpl", "rvv_copy"],
     ["ntt_roots_initialize", "get_ntt_root", "rvv_ntt_shoup_table"]),
    ("rvv_ntt_kl", "Vector KL, twiddles reloaded (`kl_v1`)", ["rvv_ntt_kl_inpl", "rvv_ntt_copy"],
     ["ntt_roots_initialize", "get_ntt_root", "rvv_ntt_shoup_table"]),
    ("rvv_ntt_kl_reuse", "Vector KL, twiddles in registers (`kl_reuse`)",
     ["rvv_ntt_kl_reuse_inpl", "rvv_ntt_copy"],
     ["ntt_roots_initialize", "get_ntt_root", "rvv_ntt_shoup_table"]),
    ("rvv_ntt_kl_lazy", "Vector KL, registers + lazy reduction (`kl_lazy`)", ["rvv_ntt_kl_lazy_inpl"],
     ["ntt_roots_initialize", "get_ntt_root", "rvv_ntt_shoup_table"]),
]


def parse_mem(paths):
    """Returns {(vlen, lmul, variant, n): (tables_B, buffers_B, static_B)}."""
    mem = {}
    for path in paths:
        with open(path, errors="replace") as f:
            for line in f:
                m = re.search(r"MEM,(\d+),(\d+),(\w+),(\d+),(\d+),(\d+),(\d+)", line)
                if m:
                    v, l, name, n, t, b, st = m.groups()
                    mem[(int(v), int(l), name, int(n))] = (int(t), int(b), int(st))
    return mem


def code_sizes(elfs):
    """Largest size of each function symbol over the given ELFs (a function can
    be missing from an ELF whose firmware did not use it)."""
    nm = shutil.which("riscv32-unknown-elf-nm")
    if not nm and os.environ.get("RISCV"):
        cand = os.path.join(os.environ["RISCV"], "bin", "riscv32-unknown-elf-nm")
        nm = cand if os.path.exists(cand) else None
    if not nm:
        print("warning: riscv32-unknown-elf-nm not found, no code sizes", file=sys.stderr)
        return {}
    sizes = {}
    for elf in elfs:
        try:
            out = subprocess.run([nm, "-S", elf], capture_output=True, text=True, check=True).stdout
        except (OSError, subprocess.CalledProcessError):
            continue
        for line in out.splitlines():
            p = line.split()
            if len(p) == 4 and p[2].lower() == "t":
                base = p[3].split(".")[0]  # drop .isra.0 / .part.0 suffixes
                sizes[base] = max(sizes.get(base, 0), int(p[1], 16))
    return sizes


def mem_table(mem, code, labels):
    ns = sorted({k[3] for k in mem})
    out = ["#### NTT memory", "",
           "RAM used besides the polynomial itself (bytes): twiddle tables + work buffers. "
           "Static arrays and code are listed separately. Tables and buffers are reused "
           "for every prime.", ""]
    head = ["Variant"] + [f"N={n}" for n in ns] + ["Static (B)", "NTT code (B)", "Table generation code (B)"]
    out.append("| " + " | ".join(head) + " |")
    out.append("|---|" + "---:|" * (len(head) - 1))
    for var, label, sym_ntt, sym_gen in NTT_VARIANTS:
        keys = [k for k in mem if k[2] == var]
        if not keys:
            continue
        cells = []
        for n in ns:
            vals = {mem[k][0] + mem[k][1] for k in keys if k[3] == n}
            cells.append(fmt_int(max(vals)) if vals else "–")
        statics = sorted({mem[k][2] for k in keys})
        st = "0" if statics == [0] else f"{fmt_int(statics[0])}–{fmt_int(statics[-1])} (see below)"
        c_ntt = sum(code.get(sname, 0) for sname in sym_ntt)
        c_gen = sum(code.get(sname, 0) for sname in sym_gen)
        cells += [st, fmt_int(c_ntt) if c_ntt else "–",  # "–": not in the measured firmware
                  (fmt_int(c_gen) if c_gen else "–") if code else "–"]
        out.append(f"| {label} | " + " | ".join(cells) + " |")
    # static memory of the vector KL NTT per configuration and LMUL
    st = {(k[0], k[1]): mem[k][2] for k in mem if k[2] in ("rvv_ntt", "rvv_ntt_kl")}
    if st and any(st.values()):
        vlens = sorted({k[0] for k in st}); lmuls = sorted({k[1] for k in st})
        out += ["", "Static twiddle-pattern buffers of `kl_v1` (bytes, 2 × VLEN/32 × LMUL words):", "",
                "| Configuration | " + " | ".join(f"LMUL={l}" for l in lmuls) + " |",
                "|---|" + "---:|" * len(lmuls)]
        for v in vlens:
            out.append(f"| {cfg_head(labels.get(v, f'VLEN={v}'), v)} | "
                       + " | ".join(fmt_int(st[(v, l)]) if (v, l) in st else "–" for l in lmuls) + " |")
    out += ["", "Table generation code: the root generation of the library (`ntt_roots_initialize`, "
            "`get_ntt_root`) is shared by the one-shot and both vector variants; the vector KL NTT adds "
            "`rvv_ntt_shoup_table`. Fast mode: the (root, quotient) table is loaded precomputed from flash "
            "(8N bytes of flash per prime), so it needs no generation code.", ""]
    return "\n".join(out)


def fmt_int(v):
    return f"{v:,}".replace(",", " ")  # thin space as thousands separator


def cell(r):
    if r is None:
        return "–"
    if r["status"] == "SKIP":
        return "skipped"
    if r["rc"] == 0:
        return "–"
    txt = fmt_int(r["rc"])
    if r["sc"] and r["rc"] and r["status"] in ("PASS", "FAIL"):
        txt += f" ({r['sc'] / r['rc']:.2f}×)"
    if r["status"] == "FAIL":
        txt += " **FAIL**"
    return txt


def cfg_head(name, vlen):
    """Heading of a configuration: its name, followed by its VLEN unless the
    name already contains it (presets VLEN2048, VLEN4096)."""
    return name if str(vlen) in name else f"{name} (VLEN={vlen})"


def col_name(key, labels, multi_lmul):
    vlen, lmul = key
    name = labels.get(vlen, f"VLEN={vlen}")
    return f"{name} LMUL={lmul}" if multi_lmul else name


def table(runs, labels):
    vlens = sorted(runs)  # (vlen, lmul) pairs: configurations, then LMUL
    multi_lmul = len({k[1] for k in vlens}) > 1
    keys = OrderedDict()
    for v in vlens:
        for k in runs[v]["rows"]:
            keys[k] = True

    out = []
    cfg = ", ".join(
        f"{col_name(v, labels, multi_lmul)}: VLEN={v[0]}, LMUL={v[1]}" for v in vlens
    )
    out.append(f"Configurations: {cfg}. Cells: RVV cycles (speedup vs scalar).")
    out.append("")

    # prof_* rows (scalar profile) are rendered by profile_to_md.py
    groups = list(GROUP_TITLES) + sorted(
        {k[0] for k in keys if not k[0].startswith("prof_")} - set(GROUP_TITLES)
    )
    for g in groups:
        gkeys = [k for k in keys if k[0] == g]
        if not gkeys:
            continue
        out.append(f"#### {GROUP_TITLES.get(g, g)}")
        out.append("")
        head = ["Function", "N", "Scalar (cycles)"] + [
            cfg_head(col_name(v, labels, multi_lmul), v[0]) for v in vlens
        ]
        out.append("| " + " | ".join(head) + " |")
        out.append("|" + "|".join(["---"] * 2 + ["---:"] * (len(head) - 2)) + "|")
        for k in gkeys:
            rows = [runs[v]["rows"].get(k) for v in vlens]
            scal = [r["sc"] for r in rows if r and r["sc"]]
            if scal and max(scal) - min(scal) > 0.01 * min(scal):
                print(f"warning: scalar cycles of {k} differ between runs: {scal}", file=sys.stderr)
            sc = fmt_int(min(scal)) if scal else "–"
            out.append(f"| `{k[1]}` | {k[2]} | {sc} | " + " | ".join(cell(r) for r in rows) + " |")
        out.append("")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="+", help="UART logs, one per configuration")
    ap.add_argument("--label", action="append", default=[], metavar="VLEN=NAME",
                    help="name of the configuration with this VLEN (default: 2048=VLEN2048 4096=VLEN4096)")
    ap.add_argument("--update", metavar="README", help="replace the results section of this file")
    ap.add_argument("--elf", nargs="+", default=[], metavar="ELF",
                    help="firmware ELF(s), for the code size of the NTT functions")
    args = ap.parse_args()

    labels = dict(DEFAULT_LABELS)
    for lab in args.label:
        v, name = lab.split("=", 1)
        labels[int(v)] = name

    runs = parse(args.logs)
    if not runs:
        sys.exit("no RES lines found")
    md = table(runs, labels)
    mem = parse_mem(args.logs)
    if mem:
        md += "\n" + mem_table(mem, code_sizes(args.elf), labels)

    if args.update:
        text = open(args.update).read()
        if BEGIN not in text or END not in text:
            sys.exit(f"{args.update}: markers {BEGIN} / {END} not found")
        pre, rest = text.split(BEGIN, 1)
        _, post = rest.split(END, 1)
        open(args.update, "w").write(pre + BEGIN + "\n" + md + "\n" + END + post)
        print(f"updated {args.update}")
    else:
        print(md)


if __name__ == "__main__":
    main()
