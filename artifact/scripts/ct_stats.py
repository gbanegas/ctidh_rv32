#!/usr/bin/env python3
"""ct_stats.py <fp-*.log>... -- timing-class statistics from test_ctidh_fp.

For each log, operation and class: n, min, max, mean and standard deviation
(from the sum and sum of squares the test prints), and Welch's t statistic
of the class against the 'random' class.  |t| > 4.5 is the usual dudect /
TVLA threshold for a detectable difference.  Prints one row per class and a
summary line (max |t|) per operation.
"""
import math
import re
import sys

PAT = re.compile(r'ct (fp_\w+) (\S+)\s+(n=(\d+) min|max|sum|sumsq|mean x100) ?(\d+)')


def parse(path):
    data = {}
    for line in open(path, errors='replace'):
        line = line.strip().replace('\r', '')
        m = re.match(r'ct (fp_\w+) (\S+)\s+n=(\d+) min (\d+)', line)
        if m:
            d = data.setdefault(m[1], {}).setdefault(m[2], {})
            d['n'], d['min'] = int(m[3]), int(m[4])
            continue
        m = re.match(r'ct (fp_\w+) (\S+)\s+(max|sum|sumsq) (\d+)', line)
        if m:
            data.setdefault(m[1], {}).setdefault(m[2], {})[m[3]] = int(m[4])
    return data


def stats(d):
    n, s, q = d['n'], d['sum'], d['sumsq']
    mean = s / n
    var = max(q / n - mean * mean, 0.0) * n / (n - 1)
    return mean, var


def main():
    for path in sys.argv[1:]:
        data = parse(path)
        for op, classes in data.items():
            if 'random' not in classes or 'sumsq' not in classes['random']:
                continue
            mr, vr = stats(classes['random'])
            nr = classes['random']['n']
            worst = 0.0
            for cls, d in classes.items():
                mean, var = stats(d)
                if cls == 'random':
                    t = 0.0
                else:
                    se = math.sqrt(var / d['n'] + vr / nr)
                    t = (mean - mr) / se if se > 0 else (0.0 if mean == mr else math.inf)
                worst = max(worst, abs(t))
                print(f'{path.split("/")[-1]:16s} {op:8s} {cls:7s} n={d["n"]:5d} '
                      f'min={d["min"]:7d} max={d["max"]:7d} mean={mean:11.3f} '
                      f'sd={math.sqrt(var):6.3f} t={t:7.2f}')
            print(f'{path.split("/")[-1]:16s} {op:8s} max |t| vs random = {worst:.2f}')


if __name__ == '__main__':
    main()
