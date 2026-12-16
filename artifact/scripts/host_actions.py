#!/usr/bin/env python3
"""host_actions.py <ctidh-B.log>... -- mean multiplications (incl. squarings),
coefficient of variation, and largest action relative to the mean."""
import statistics, sys
for path in sys.argv[1:]:
    m = [int(l.split()[3]) for l in open(path) if l.startswith('act ')]
    mu = statistics.fmean(m)
    print(f'{path.split("/")[-1]:16s} n={len(m):5d} mean={mu:10.0f} '
          f'cv={100 * statistics.stdev(m) / mu:5.2f}% max/mean-1={100 * (max(m) / mu - 1):5.1f}%')
