#!/usr/bin/env python3
"""ct_actions.py <log>... -- whole-action timing classes from test_ctidh_fp
built with CT_ACTIONS: lines "actct R|F <cycles> <multiplication calls>".
Class R: a fresh random private key per action; class F: one fixed key.
Prints per class n, mean, standard deviation, min and max, and Welch's t
of F against R for the cycles and for the calls (|t| > 4.5: distinguishable).
"""
import math
import re
import statistics as st
import sys


def welch(a, b):
    se = math.sqrt(st.variance(a) / len(a) + st.variance(b) / len(b))
    return (st.mean(a) - st.mean(b)) / se if se else 0.0


def welch_ci(a, b, level=0.95):
    """Welch interval for mean(a) - mean(b), in percent of mean(b):
    Student's t with Welch-Satterthwaite degrees of freedom."""
    from scipy import stats
    va, vb = st.variance(a) / len(a), st.variance(b) / len(b)
    se = math.sqrt(va + vb)
    df = (va + vb) ** 2 / (va ** 2 / (len(a) - 1) + vb ** 2 / (len(b) - 1))
    q = stats.t.ppf(0.5 + level / 2, df)
    d, m = st.mean(a) - st.mean(b), st.mean(b)
    return 100 * d / m, 100 * (d - q * se) / m, 100 * (d + q * se) / m, df


for path in sys.argv[1:]:
    cls = {'R': ([], []), 'F': ([], [])}
    for line in open(path, errors='replace'):
        m = re.match(r'actct ([RF]) (\d+) (\d+)', line.replace('\r', '').strip())
        if m:
            cls[m[1]][0].append(int(m[2]))
            cls[m[1]][1].append(int(m[3]))
    name = path.split('/')[-1]
    for k, (cyc, calls) in cls.items():
        if cyc:
            print(f'{name:18s} {k} n={len(cyc):4d} cycles mean={st.mean(cyc):.4g} sd={st.stdev(cyc):.3g} '
                  f'({100 * st.stdev(cyc) / st.mean(cyc):.1f}%) min={min(cyc):.4g} max={max(cyc):.4g}')
    if len(cls['R'][0]) > 1 and len(cls['F'][0]) > 1:
        print(f'{name:18s} t(F vs R): cycles {welch(cls["F"][0], cls["R"][0]):.2f}, '
              f'calls {welch(cls["F"][1], cls["R"][1]):.2f}')
        dd, lo, hi, df = welch_ci(cls['F'][0], cls['R'][0])
        print(f'{name:18s} F-R cycles {dd:+.2f}% 95% CI [{lo:.2f}, {hi:.2f}]% (df {df:.0f})')
