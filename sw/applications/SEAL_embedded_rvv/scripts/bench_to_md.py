#!/usr/bin/env python3
"""Turn SEAL_embedded_rvv UART logs into a markdown results table.

Each log is the UART output of one run (one bitstream / Vicuna configuration).
The configuration is identified by the VLEN printed in every RES line.

Usage:
    bench_to_md.py low.log medium.log high.log            # table to stdout
    bench_to_md.py *.log --update ../README.md            # rewrite README section
    bench_to_md.py run.log --label 64=LOW --label 512=MEDIUM

RES line format (see bench.h):
    RES,<vlen>,<lmul>,<group>,<name>,<n>,<scalar_cyc>,<rvv_cyc>,
        <scalar_instret>,<rvv_instret>,<scalar_spread>,<rvv_spread>,<status>
"""
import argparse
import re
import sys
from collections import OrderedDict

DEFAULT_LABELS = {128: "LOW", 512: "MEDIUM", 2048: "HIGH"}
BEGIN = "<!-- BENCH_RESULTS_BEGIN -->"
END = "<!-- BENCH_RESULTS_END -->"

GROUP_TITLES = OrderedDict(
    [
        ("kernel", "Kernels (one call, first prime)"),
        ("sym_total", "ckks_encode_encrypt_sym: whole function (all primes)"),
        ("sym_step", "ckks_encode_encrypt_sym: per step (summed over primes)"),
        ("asym_total", "ckks_encode_encrypt_asym: whole function (all primes)"),
        ("asym_step", "ckks_encode_encrypt_asym: per step (summed over primes)"),
        ("setup", "One-time setup of the RVV NTT (per prime, not in the totals)"),
        ("encode", "Encoding (floating point, not vectorized)"),
    ]
)


def parse(paths):
    """Returns {vlen: {"lmul": int, "rows": {(group, name, n): dict}}}."""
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
                run = runs.setdefault(int(vlen), {"lmul": int(lmul), "rows": OrderedDict()})
                run["rows"][(group, name, int(n))] = dict(
                    sc=sc, rc=rc, si=si, ri=ri, ss=ss, rs=rs, status=status
                )
    return runs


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


def table(runs, labels):
    vlens = sorted(runs)
    keys = OrderedDict()
    for v in vlens:
        for k in runs[v]["rows"]:
            keys[k] = True

    out = []
    cfg = ", ".join(
        f"{labels.get(v, f'VLEN={v}')}: VLEN={v}, LMUL={runs[v]['lmul']}" for v in vlens
    )
    out.append(f"Configurations: {cfg}. Cells: RVV cycles (speedup vs scalar).")
    out.append("")

    groups = list(GROUP_TITLES) + sorted({k[0] for k in keys} - set(GROUP_TITLES))
    for g in groups:
        gkeys = [k for k in keys if k[0] == g]
        if not gkeys:
            continue
        out.append(f"#### {GROUP_TITLES.get(g, g)}")
        out.append("")
        head = ["Function", "N", "Scalar (cycles)"] + [
            f"{labels.get(v, f'VLEN={v}')} (VLEN={v})" for v in vlens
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
                    help="name of the configuration with this VLEN (default: 128=LOW 512=MEDIUM 2048=HIGH)")
    ap.add_argument("--update", metavar="README", help="replace the results section of this file")
    args = ap.parse_args()

    labels = dict(DEFAULT_LABELS)
    for lab in args.label:
        v, name = lab.split("=", 1)
        labels[int(v)] = name

    runs = parse(args.logs)
    if not runs:
        sys.exit("no RES lines found")
    md = table(runs, labels)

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
