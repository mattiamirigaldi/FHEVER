#!/usr/bin/env python3
"""Summary of one scalar profile run of SEAL-Embedded (one N, one library
version), from the UART logs of scripts/seal_benchmark/seal_embedded_profile.sh:

  encode  prof_encode rows: ckks_encode_base step by step
  sym     prof_sample_sym (ckks_sym_init) + sym_step / sym_total rows
  asym    prof_sample_asym (ckks_asym_init steps) + asym_step / asym_total rows

One message = encoding + sampling + encryption over all primes:
  Encoding    ckks_encode_base (sum of its steps); "IFFT" is the IFFT alone
  Sampling    ckks_sym_init / ckks_asym_init, plus, for the symmetric flow,
              sample_poly_uniform (the polynomial a, drawn again for every
              prime inside ckks_encode_encrypt_sym)
  Encryption  the library's ckks_encode_encrypt_* (all primes) minus the
              sampling of a; "NTT" is the sum of all forward NTTs of all
              primes (sym: ntt(s), ntt(m+e); asym: ntt(u), ntt(e1), ntt(m+e0))

Usage:
  profile_to_md.py --n 4096 --version balanced --md out.md [--svg out.svg]
                   [--meta meta.txt] logs...
"""
import argparse
import math
import re
import sys

RES = re.compile(r"RES,([^\r\n]*)")
HEAP = re.compile(r"HEAP,(\d+),(\d+)")

VERSIONS = {
    "balanced": ("library defaults: IFFT roots computed on the fly (soft-float sin/cos), "
                 "NTT roots computed once per prime (\"one-shot\", Barrett butterflies), "
                 "index map computed once"),
    "fast": ("IFFT roots and NTT roots loaded: copied from the adapter's tables "
             "(params/n<N>), NTT with Shoup quotients and lazy Harvey butterflies "
             "(SE_IFFT_TYPE 1, SE_NTT_TYPE 3, SE_DATA_LOAD_TYPE 1)"),
}

SLICES = [  # key, label, colour (categorical slots 1-5, fixed order)
    ("ifft", "Encoding: IFFT", "#257de0"),
    ("enc_other", "Encoding: other", "#f47230"),
    ("sampling", "Sampling (PRNG)", "#00b894"),
    ("ntt", "Encryption: NTT", "#f2a600"),
    ("other", "Encryption: other", "#ee7fac"),
]


def parse(paths):
    """{(group, name): (cycles, status)} (last value wins), heap peaks."""
    rows, heap = {}, []
    for p in paths:
        with open(p, errors="replace") as f:
            for line in f:
                m = HEAP.search(line)
                if m:
                    heap.append((int(m.group(1)), int(m.group(2))))
                    continue
                m = RES.search(line)
                if not m:
                    continue
                fl = m.group(1).split(",")
                if len(fl) < 12:
                    continue
                # vlen, lmul, group, name..., n, sc, rc, si, ri, ss, rs, status
                group, name = fl[2], ",".join(fl[3:len(fl) - 8])
                rows[(group, name)] = (int(fl[-7]), fl[-1])
    return rows, heap


def get(rows, group, name, default=None):
    v = rows.get((group, name))
    return v[0] if v else default


def steps_of(rows, group):
    return [(name, c) for (g, name), (c, _) in rows.items() if g == group]


def fmt(v):
    return f"{v:,}"


def pct(v, t):
    return f"{100.0 * v / t:.1f} %" if t else "–"


def build(rows):
    """Slices of the two flows and the step tables. Raises KeyError if a
    required row is missing."""
    enc_steps = [(nm, c) for nm, c in steps_of(rows, "prof_encode")
                 if nm not in ("check", "ckks_encode_base") and not nm.startswith("ckks_encode_base (")]
    encode = get(rows, "prof_encode", "ckks_encode_base")
    ifft = get(rows, "prof_encode", "ifft")
    if encode is None or ifft is None:
        raise KeyError("prof_encode rows (encode job)")
    out = {"encode": encode, "enc_steps": enc_steps, "flows": {}}
    for kind in ("sym", "asym"):
        total = get(rows, f"{kind}_total", f"ckks_encode_encrypt_{kind}")
        init = get(rows, f"prof_sample_{kind}", f"ckks_{kind}_init")
        if total is None or init is None:
            out["flows"][kind] = None
            continue
        st = steps_of(rows, f"{kind}_step")
        ntt = sum(c for nm, c in st if nm.startswith("ntt("))
        sample_a = sum(c for nm, c in st if nm == "sample_poly_uniform")
        enc = total - sample_a
        out["flows"][kind] = {
            "slices": {"ifft": ifft, "enc_other": encode - ifft, "sampling": init + sample_a,
                       "ntt": ntt, "other": enc - ntt},
            "total_lib": total, "init": init, "sample_a": sample_a, "enc": enc, "ntt": ntt,
            "steps": st, "status": rows.get((f"{kind}_total", f"ckks_encode_encrypt_{kind}"), (0, "?"))[1],
            "init_steps": [(nm, c) for nm, c in steps_of(rows, f"prof_sample_{kind}")
                           if nm not in ("check", f"ckks_{kind}_init")],
        }
    return out


def markdown(n, version, d, meta, heap, checks):
    nprimes = {1024: 1, 2048: 1, 4096: 3}.get(n, "?")
    o = [f"# SEAL-Embedded scalar profile: N = {n}, {version} version", ""]
    o += [f"One message encoded and encrypted on X-HEEP's cve2 core (CV32E20) alone (RV32IMC, no FPU: "
          f"the encoding's doubles run in soft-float). N = {n}, {nprimes} "
          f"prime{'s' if nprimes != 1 else ''}. Cycles from `mcycle`, exact (no caches).", ""]
    o += [f"- **Version:** {version}: {VERSIONS.get(version, '?').replace('<N>', str(n))}"]
    o += [f"- **{line.split(':', 1)[0].capitalize()}:** {line.split(':', 1)[1].strip()}" for line in meta]
    if heap:
        peak, size = max(heap)
        o += [f"- **Peak heap use:** {fmt(peak)} of {fmt(size)} bytes"]
    o += [""]

    flows = [(k, d["flows"][k]) for k in ("sym", "asym") if d["flows"][k]]
    o += ["## Where the cycles go", "",
          "| Flow | Total | Encoding | of which IFFT | Sampling | Encryption | of which NTT "
          "| NTT / encryption | Speed-up if NTT took 0 | Speed-up if encryption took 0 |",
          "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for k, f in flows:
        s = f["slices"]
        t = sum(s.values())
        o.append(f"| {'Symmetric' if k == 'sym' else 'Asymmetric'} | {t / 1e6:.2f} M "
                 f"| {pct(s['ifft'] + s['enc_other'], t)} | {pct(s['ifft'], t)} | {pct(s['sampling'], t)} "
                 f"| {pct(f['enc'], t)} | {pct(f['ntt'], t)} | {pct(f['ntt'], f['enc'])} "
                 f"| {t / (t - f['ntt']):.2f}× | {t / (t - f['enc']):.2f}× |")
    o += ["", "Encryption = `ckks_encode_encrypt_*` over all primes, without the sampling of `a` "
          "(symmetric), which is counted as sampling. NTT = every forward NTT of every prime "
          "(symmetric: `ntt(s)`, `ntt(m+e)`; asymmetric: `ntt(u)`, `ntt(e1)`, `ntt(m+e0)`). "
          "The last two columns bound what accelerating only the NTT, or the whole encryption, "
          "can gain on the full message.", ""]

    o += ["## Cycles per component", "",
          "| Component | " + " | ".join(f"{'Symmetric' if k == 'sym' else 'Asymmetric'} | %" for k, _ in flows) + " |",
          "|---|" + "---:|---:|" * len(flows)]
    for key, label, _ in SLICES:
        cells = []
        for _, f in flows:
            t = sum(f["slices"].values())
            cells += [fmt(f["slices"][key]), pct(f["slices"][key], t)]
        o.append(f"| {label} | " + " | ".join(cells) + " |")
    o.append("| **Total** | " + " | ".join(f"**{fmt(sum(f['slices'].values()))}** | 100 %" for _, f in flows) + " |")
    o += [""]

    o += ["## Encoding: `ckks_encode_base` step by step", "", "| Step | Cycles | % of encoding |", "|---|---:|---:|"]
    for nm, c in d["enc_steps"]:
        o.append(f"| {nm} | {fmt(c)} | {pct(c, d['encode'])} |")
    o += [f"| **total** | **{fmt(d['encode'])}** | 100 % |", ""]

    o += ["## Sampling (once per message, before the per-prime encryption)", "",
          "| Step | Cycles |", "|---|---:|"]
    for k, f in flows:
        if k == "sym":
            o.append(f"| `ckks_sym_init` (two PRNG resets, e by CBD added to the plaintext) | {fmt(f['init'])} |")
            o.append(f"| `sample_poly_uniform` (a, every prime; inside the encryption) | {fmt(f['sample_a'])} |")
        else:
            for nm, c in f["init_steps"]:
                o.append(f"| `ckks_asym_init`: {nm} | {fmt(c)} |")
            o.append(f"| **`ckks_asym_init`** | **{fmt(f['init'])}** |")
    o += [""]

    for k, f in flows:
        name = f"ckks_encode_encrypt_{k}"
        o += [f"## Encryption: `{name}` step by step (summed over the primes)", "",
              "| Step | Cycles | % of the encryption call |", "|---|---:|---:|"]
        for nm, c in f["steps"]:
            o.append(f"| `{nm}` | {fmt(c)} | {pct(c, f['total_lib'])} |")
        o += [f"| sum of the steps | {fmt(sum(c for _, c in f['steps']))} | "
              f"{pct(sum(c for _, c in f['steps']), f['total_lib'])} |",
              f"| **`{name}` (library call)** | **{fmt(f['total_lib'])}** | 100 % |", ""]

    o += ["## Checks", ""]
    o += [f"- {g}: {st}" for g, st in checks] or ["- none reported"]
    o += ["", "Generated by `sw/applications/SEAL_embedded_rvv/scripts/profile_to_md.py`."]
    return "\n".join(o) + "\n"


def pie_svg(n, version, pies):
    """pies: [(title, {key: cycles})]. One SVG, pies side by side, one legend."""
    R, col_w, pad = 110, 340, 20
    W = pad * 2 + col_w * max(2, len(pies))
    title_y, pie_title_y = 30, 66
    cy = pie_title_y + 40 + R
    legend_y = cy + R + 46
    H = legend_y + 26 * ((len(SLICES) + 2) // 3) + 8
    ink, ink2, surf = "#191919", "#666666", "#ffffff"
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
         f'font-family="Helvetica, Arial, sans-serif">',
         f'<rect width="{W}" height="{H}" fill="{surf}"/>',
         f'<text x="{pad}" y="{title_y}" font-size="16" font-weight="600" fill="{ink}">'
         f'Encode + encrypt one message on cve2 (N = {n}, {version} version)</text>']
    for i, (title, s) in enumerate(pies):
        cx = pad + col_w * i + col_w / 2
        tot = sum(s.values())
        o.append(f'<text x="{cx}" y="{pie_title_y}" text-anchor="middle" font-size="14" fill="{ink}">'
                 f'<tspan font-weight="600">{title}</tspan>'
                 f'<tspan fill="{ink2}"> · {tot / 1e6:.1f} M cycles</tspan></text>')
        a0 = -math.pi / 2
        for key, label, col in SLICES:
            v = s.get(key, 0)
            if v <= 0:
                continue
            a1 = a0 + 2 * math.pi * v / tot
            x0, y0 = cx + R * math.cos(a0), cy + R * math.sin(a0)
            x1, y1 = cx + R * math.cos(a1), cy + R * math.sin(a1)
            large = 1 if a1 - a0 > math.pi else 0
            o.append(f'<path d="M{cx:.1f},{cy:.1f} L{x0:.1f},{y0:.1f} A{R},{R} 0 {large} 1 {x1:.1f},{y1:.1f} Z" '
                     f'fill="{col}" stroke="{surf}" stroke-width="2" stroke-linejoin="round">'
                     f'<title>{label}: {v:,} cycles ({100 * v / tot:.1f} %)</title></path>')
            share = 100 * v / tot
            if share >= 1.5:
                am = (a0 + a1) / 2
                lx, ly = cx + (R + 14) * math.cos(am), cy + (R + 14) * math.sin(am)
                anchor = "start" if math.cos(am) > 0.25 else "end" if math.cos(am) < -0.25 else "middle"
                o.append(f'<text x="{lx:.1f}" y="{ly + 5:.1f}" text-anchor="{anchor}" font-size="13" '
                         f'fill="{ink}">{share:.0f} %</text>')
            a0 = a1
    for j, (key, label, col) in enumerate(SLICES):
        lx = pad + 30 + (j % 3) * 220
        ly = legend_y + (j // 3) * 26
        o.append(f'<rect x="{lx}" y="{ly - 11}" width="14" height="14" rx="3" fill="{col}"/>')
        o.append(f'<text x="{lx + 22}" y="{ly + 1}" font-size="13" fill="{ink}">{label}</text>')
    o.append("</svg>")
    return "\n".join(o) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="+", help="uart0.log of the encode, sym and asym jobs")
    ap.add_argument("--n", type=int, required=True)
    ap.add_argument("--version", required=True)
    ap.add_argument("--md", required=True, help="markdown summary to write")
    ap.add_argument("--svg", help="pie charts to write")
    ap.add_argument("--meta", help="text file with 'key: value' lines for the header")
    a = ap.parse_args()

    rows, heap = parse(a.logs)
    try:
        d = build(rows)
    except KeyError as e:
        sys.exit(f"missing {e} in {' '.join(a.logs)}")
    if not any(d["flows"].values()):
        sys.exit("no complete symmetric or asymmetric flow in the logs")
    meta = []
    if a.meta:
        try:
            meta = [l.strip() for l in open(a.meta) if ":" in l]
        except OSError:
            pass
    checks = [(g, st) for (g, nm), (_, st) in rows.items()
              if (nm == "check" or g.endswith("_total")) and st in ("PASS", "FAIL")]
    with open(a.md, "w") as f:
        f.write(markdown(a.n, a.version, d, meta, heap, checks))
    print(f"wrote {a.md}")
    if a.svg:
        pies = [("Symmetric" if k == "sym" else "Asymmetric", d["flows"][k]["slices"])
                for k in ("sym", "asym") if d["flows"][k]]
        with open(a.svg, "w") as f:
            f.write(pie_svg(a.n, a.version, pies))
        print(f"wrote {a.svg}")
    failed = [g for g, st in checks if st == "FAIL"]
    if failed:
        print("FAILED checks: " + ", ".join(failed), file=sys.stderr)
        sys.exit(2)


if __name__ == "__main__":
    main()
