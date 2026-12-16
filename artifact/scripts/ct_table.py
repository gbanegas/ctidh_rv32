#!/usr/bin/env python3
"""ct_table.py <ct-hw-511.log> <ct-hw-1024.log> <ct-hw-2048.log>

Rows of the accelerator timing table: per operation, range and mean over all
classes, range of the per-class standard deviations, Delta = the largest bound
of the simultaneous 95% confidence intervals of (class mean - random mean)
(Bonferroni over 3 primes x 3 operations x 6 classes = 54 comparisons), and
the largest Welch |t| against the random class.  When a class takes only two
latencies, min and min+1, it also prints how many samples took each.
"""
import math
import sys
from statistics import NormalDist

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from ct_stats import parse, stats

Z = NormalDist().inv_cdf(1 - 0.05 / (2 * 54))
for path, bits in zip(sys.argv[1:], (511, 1020, 2047)):
    for op, classes in parse(path).items():
        mr, vr = stats(classes['random']); nr = classes['random']['n']
        lo = min(d['min'] for d in classes.values()); hi = max(d['max'] for d in classes.values())
        N = sum(d['n'] for d in classes.values()); S = sum(d['sum'] for d in classes.values())
        sds = [math.sqrt(stats(d)[1]) for d in classes.values()]
        delta = tmax = 0.0
        for c, d in classes.items():
            if c == 'random':
                continue
            m, v = stats(d); se = math.sqrt(v / d['n'] + vr / nr)
            delta = max(delta, abs(m - mr) + Z * se)
            tmax = max(tmax, abs(m - mr) / se if se else 0.0)
        print(f'{bits} {op:8s} range {lo}-{hi} mean {S / N:.3f} sd {min(sds):.3f}-{max(sds):.3f} '
              f'Delta {delta:.4f} max|t| {tmax:.2f} n {N}')
        for c, d in classes.items():
            if d['max'] - d['min'] <= 1:
                up = d['sum'] - d['n'] * d['min']
                print(f'      {c:7s} n={d["n"]:8d}  {d["min"]}: {d["n"] - up:8d}  {d["min"] + 1}: {up:8d}')
