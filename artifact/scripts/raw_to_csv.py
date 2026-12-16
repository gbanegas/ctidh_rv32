#!/usr/bin/env python3
"""
raw_to_csv.py — turn the QEMU measurement logs into the paper's CSV files.

    python3 paper/scripts/raw_to_csv.py paper/data/raw paper/data

Inputs (paper/data/raw/, produced by paper/scripts/collect.sh):
  raw_fp.txt    test_ctidh_fp output, lines "<backend> <size>: ...",
                QEMU -icount shift=0, so 1 timer tick = 100 instructions
  raw_nike.txt  test_nike output under -icount, lines "nike <size>: ..."
  raw_size.txt  "lib <size> text data bss" and "asm <size> text"
  raw_ablation.txt  (optional) validation/08_ablation.sh
  c3/*.log      (optional) ESP32-C3 board logs, validation/07_c3_board.sh
Outputs: qemu_fp.csv, qemu_action.csv, qemu_nike.csv, codesize.csv,
  ablation.csv, c3_*.csv
"""

import csv
import re
import sys
from pathlib import Path

raw, out = Path(sys.argv[1]), Path(sys.argv[2])
TICK = 100  # instructions per timer tick under -icount shift=0

fp_rows, act = [], {}
for line in (raw / 'raw_fp.txt').read_text().splitlines():
    m = re.match(r'(c|asm) (\d+): (.*)$', line)
    if not m:
        continue
    be, size, rest = m.group(1), int(m.group(2)), m.group(3).strip()
    a = act.setdefault((size, be), {'size': size, 'backend': be})
    if (mm := re.match(r'(fp_\w+)\s+(\d+) ticks / (\d+)', rest)):
        op, ticks, reps = mm.group(1), int(mm.group(2)), int(mm.group(3))
        fp_rows.append({'size': size, 'backend': be, 'op': op,
                        'instructions': round(ticks * TICK / reps)})
    elif (mm := re.match(r'action stack: (\d+) bytes', rest)):
        a['stack_bytes'] = int(mm.group(1))
    elif (mm := re.match(r'action\s+(\d+) ticks', rest)):
        a['action_instructions'] = int(mm.group(1)) * TICK
    elif (mm := re.match(r'action ops: mulsq (\d+)', rest)):
        a['mulsq'] = int(mm.group(1))
    elif (mm := re.match(r'sq\s+(\d+)', rest)):
        a['sq'] = int(mm.group(1))
    elif (mm := re.match(r'addsub (\d+)', rest)):
        a['addsub'] = int(mm.group(1))
    elif (mm := re.match(r'RESULT: (\w+)', rest)):
        a['selftest'] = mm.group(1)

nike = {}
for line in (raw / 'raw_nike.txt').read_text().splitlines():
    m = re.match(r'nike (\d+):\s+(keygen|shared) cycles: (\d+)', line)
    if m:
        size, op, ticks = int(m.group(1)), m.group(2), int(m.group(3))
        nike.setdefault((size, op), []).append(ticks * TICK)

sizes = {}
for line in (raw / 'raw_size.txt').read_text().splitlines():
    p = line.split()
    if p and p[0] == 'lib':
        sizes.setdefault(int(p[1]), {})['lib_text'] = int(p[2])
    elif p and p[0] == 'asm':
        sizes.setdefault(int(p[1]), {})['asm_text'] = int(p[2])


upstream = []
p = raw / 'raw_stack_upstream.txt'
if p.exists():
    for line in p.read_text().splitlines():
        m = re.match(r'upstream (\d+): action stack: (\d+) bytes', line)
        if m:
            upstream.append({'size': int(m.group(1)), 'bytes': int(m.group(2))})

fit = []
p = raw / 'raw_fit.txt'
if p.exists():
    for line in p.read_text().splitlines():
        q = line.split()
        if len(q) == 4 and q[0] == 'fit':
            fit.append({'board': q[1], 'size': int(q[2]), 'free_bytes': int(q[3])})


def write(name, rows, fields):
    with open(out / name, 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)


write('qemu_fp.csv', fp_rows, ['size', 'backend', 'op', 'instructions'])
write('qemu_action.csv', [act[k] for k in sorted(act)],
      ['size', 'backend', 'action_instructions', 'mulsq', 'sq', 'addsub', 'stack_bytes', 'selftest'])
write('qemu_nike.csv',
      [{'size': s, 'op': op, 'run': i, 'instructions': v}
       for (s, op), vs in sorted(nike.items()) for i, v in enumerate(vs)],
      ['size', 'op', 'run', 'instructions'])
write('codesize.csv', [{'size': s, **v} for s, v in sorted(sizes.items())],
      ['size', 'asm_text', 'lib_text'])
write('qemu_stack_upstream.csv', upstream, ['size', 'bytes'])
write('fit.csv', fit, ['board', 'size', 'free_bytes'])
print('wrote qemu_fp.csv, qemu_action.csv, qemu_nike.csv, codesize.csv, qemu_stack_upstream.csv, fit.csv')

# ---- ablation (validation/08_ablation.sh): squaring and step tables ----
p = raw / 'raw_ablation.txt'
if p.exists():
    ab = {}
    for line in p.read_text().splitlines():
        m = re.match(r'(sq-shared|kern-fios|steps-\w+) (\d+): (.*)$', line)
        if not m:
            continue
        v, size, rest = m.group(1), int(m.group(2)), m.group(3).strip()
        a = ab.setdefault((size, v), {'size': size, 'variant': v})
        if (mm := re.match(r'fp_sq1\s+(\d+) ticks / (\d+)', rest)):
            a['sq_instructions'] = round(int(mm.group(1)) * TICK / int(mm.group(2)))
        elif (mm := re.match(r'action\s+(\d+) ticks', rest)):
            a['action_instructions'] = int(mm.group(1)) * TICK
        elif (mm := re.match(r'action ops: mulsq (\d+)', rest)):
            a['mulsq'] = int(mm.group(1))
        elif (mm := re.match(r'sq\s+(\d+)', rest)):
            a['sq'] = int(mm.group(1))
        elif (mm := re.match(r'addsub (\d+)', rest)):
            a['addsub'] = int(mm.group(1))
        elif (mm := re.match(r'RESULT: (\w+)', rest)):
            a['selftest'] = mm.group(1)
    write('ablation.csv', [ab[k] for k in sorted(ab)],
          ['size', 'variant', 'sq_instructions', 'action_instructions', 'mulsq', 'sq', 'addsub',
           'selftest'])
    print('wrote ablation.csv')

# ---- ESP32-C3 board logs (data/raw/c3, from validation/07_c3_board.sh) ----
c3 = raw / 'c3'
if c3.is_dir():
    def lines(p):
        return p.read_bytes().decode('utf-8', 'replace').replace('\r', '').splitlines()

    pipe = []
    if (c3 / 'pipeline.log').exists():
        for l in lines(c3 / 'pipeline.log'):
            m = re.match(r'PIPE (\w+)\s+cycles/iter=([\d.]+)', l)
            if m:
                pipe.append({'kernel': m.group(1), 'cycles_per_iter': float(m.group(2))})
    write('c3_pipeline.csv', pipe, ['kernel', 'cycles_per_iter'])

    fp_c3, act_c3, ct_c3, bench_c3 = [], [], [], []
    # Field tests: data/raw/c3-fused (three-input products, current test
    # program) replaces data/raw/c3 for the back ends and sizes it covers.
    fpfiles = {p.stem: p for p in c3.glob('fp-*.log')}
    if (raw / 'c3-fused').is_dir():
        fpfiles.update({p.stem: p for p in (raw / 'c3-fused').glob('fp-*.log')})
    # data/raw/c3-gcc15-opcache: GCC 15.2.0, operand-cached 32/64-limb
    # kernels; replaces the GCC 16.2.0 field-test logs above.
    oc = raw / 'c3-gcc15-opcache'
    for g in ('fp-asm-*.log', 'fp-hw-*.log'):
        fpfiles.update({p.stem: p for p in oc.glob(g)})
    # data/raw/c3-resident-y: accelerator driver that keeps R mod p in the
    # Y memory; replaces the accelerator logs above (fp, ct, bench).
    ry = raw / 'c3-resident-y'
    fpfiles.update({p.stem: p for p in ry.glob('fp-hw-*.log')})
    for p in [fpfiles[k] for k in sorted(fpfiles)]:
        _, be, size = p.stem.split('-')
        size = int(size)
        a = {'size': size, 'backend': be}
        ct = {}
        for l in lines(p):
            if (m := re.match(r'(fp_\w+)\s+(\d+) ticks / (\d+)', l)):
                fp_c3.append({'size': size, 'backend': be, 'op': m.group(1),
                              'cycles': round(int(m.group(2)) / int(m.group(3)))})
            elif (m := re.match(r'action stack: (\d+) bytes', l)):
                a['stack_bytes'] = int(m.group(1))
            elif (m := re.match(r'action\s+(\d+) ticks', l)):
                a['action_cycles'] = int(m.group(1))
            elif (m := re.match(r'action ops: mulsq (\d+)', l)):
                a['mulsq'] = int(m.group(1))
            elif (m := re.match(r'\s*sq\s+(\d+)', l)):
                a['sq'] = int(m.group(1))
            elif (m := re.match(r'\s*addsub (\d+)', l)):
                a['addsub'] = int(m.group(1))
            elif (m := re.match(r'RESULT: (\w+)', l)):
                a['selftest'] = m.group(1)
            elif (m := re.match(r'ct (fp_\w+) (\S+)\s+n=(\d+) min (\d+)', l)):
                ct.setdefault(m.group(1, 2), {}).update(n=int(m.group(3)), min=int(m.group(4)))
            elif (m := re.match(r'ct (fp_\w+) (\S+)\s+max (\d+)', l)):
                ct.setdefault(m.group(1, 2), {})['max'] = int(m.group(3))
            elif (m := re.match(r'ct (fp_\w+) (\S+)\s+mean x100 (\d+)', l)):
                ct.setdefault(m.group(1, 2), {})['mean'] = int(m.group(3)) / 100
        act_c3.append(a)
        for (op, cls), v in ct.items():
            ct_c3.append({'size': size, 'backend': be, 'op': op, 'class': cls, **v})
    # Prefer the same-compiler reruns and retain the historical
    # two-input accelerator benchmarks for comparison.
    baseline = {p.name: p for p in c3.glob('bench-*.log')}
    baseline.update({p.name: p for p in (raw / 'c3-asm-gcc15').glob('bench-asm-*.log')})
    baseline.update({p.name: p for p in oc.glob('bench-asm-*.log')})
    benchfiles = [(baseline[name], '') for name in sorted(baseline)]
    fused = {}
    for folder in ('c3-fused', 'c3-fused-gcc15', 'c3-resident-y'):
        fused.update({p.name: p for p in (raw / folder).glob('bench-hw-*.log')})
    benchfiles += [(fused[name], ', 3-input') for name in sorted(fused)]
    for p, variant in benchfiles:
        _, be, size = p.stem.split('-')
        vals = {}
        for l in lines(p):
            if (m := re.match(r'(keygen|shared)_(min|max|avg):\s*(\d+)', l)):
                vals.setdefault(m.group(1), {})[m.group(2)] = int(m.group(3))
            elif (m := re.match(r'iterations: (\d+)', l)):
                iters = int(m.group(1))
        for op, v in vals.items():
            if len(v) == 3:
                bench_c3.append({'board': 'ESP32-C3 (%s%s)' % ('RSA accel.' if be == 'hw' else 'asm', variant),
                                 'size': int(size), 'op': op, 'iterations': iters,
                                 'min': v['min'], 'max': v['max'], 'avg': v['avg'], 'mhz': 160,
                                 'source': 'data/raw/%s/%s' % (p.parent.name, p.name)})
    write('c3_fp.csv', fp_c3, ['size', 'backend', 'op', 'cycles'])
    write('c3_action.csv', act_c3, ['size', 'backend', 'action_cycles', 'mulsq', 'sq', 'addsub',
                                    'stack_bytes', 'selftest'])
    # Timing classes: prefer the later run with seven classes and sums of
    # squares (data/raw/c3-ct2, Welch t against 'random'), if present.
    # The long runs (data/raw/c3-ct3/ct-<be>-<size>.log, ~10^6 samples per
    # class) replace the c3-ct2 logs for the back ends and sizes they cover.
    ct2 = raw / 'c3-ct2'
    if ct2.is_dir() and list(ct2.glob('fp-*.log')):
        ct_c3 = []
        ctfiles = {tuple(p.stem.split('-')[1:]): p for p in ct2.glob('fp-*.log')}
        for d in ('c3-ct3', 'c3-ct4'):      # later runs replace earlier ones
            if (raw / d).is_dir():
                ctfiles.update({tuple(p.stem.split('-')[1:]): p for p in (raw / d).glob('ct-*.log')})
        for g in ('fp-asm-*.log', 'ct-*.log'):
            ctfiles.update({tuple(p.stem.split('-')[1:]): p for p in oc.glob(g)})
        ctfiles.update({tuple(p.stem.split('-')[1:]): p for p in ry.glob('ct-*.log')})
        # data/raw/c3-ct-fullrange: the rerun with operands drawn uniformly
        # from [0, p) (Table 8 and the assembly cycle counts of Section 5.2)
        fr = raw / 'c3-ct-fullrange'
        for g in ('fp-asm-*.log', 'ct-hw-*.log'):
            ctfiles.update({tuple(p.stem.split('-')[1:]): p for p in fr.glob(g)})
        for (be, size), p in sorted(ctfiles.items(), key=lambda kv: (kv[0][0], int(kv[0][1]))):
            ct = {}
            for l in lines(p):
                if (m := re.match(r'ct (fp_\w+) (\S+)\s+n=(\d+) min (\d+)', l)):
                    ct.setdefault(m.group(1, 2), {}).update(n=int(m.group(3)), min=int(m.group(4)))
                elif (m := re.match(r'ct (fp_\w+) (\S+)\s+(max|sum|sumsq) (\d+)', l)):
                    ct.setdefault(m.group(1, 2), {})[m.group(3)] = int(m.group(4))
            for (op, cls), v in ct.items():
                n = v['n']
                v['mean'] = v['sum'] / n
                v['var'] = max(v['sumsq'] / n - v['mean'] ** 2, 0.0) * n / (n - 1)
            for (op, cls), v in ct.items():
                r = ct[(op, 'random')]
                se = ((v['var'] / v['n']) + (r['var'] / r['n'])) ** 0.5
                t = 0.0 if cls == 'random' else ((v['mean'] - r['mean']) / se if se else 0.0)
                ct_c3.append({'size': int(size), 'backend': be, 'op': op, 'class': cls,
                              'n': v['n'], 'min': v['min'], 'max': v['max'],
                              'mean': round(v['mean'], 4), 't': round(t, 3)})
    write('c3_ct.csv', ct_c3, ['size', 'backend', 'op', 'class', 'n', 'min', 'max', 'mean', 't'])
    write('boards_c3.csv', bench_c3, ['board', 'size', 'op', 'iterations', 'min', 'max', 'avg',
                                      'mhz', 'source'])
    print('wrote c3_pipeline.csv, c3_fp.csv, c3_action.csv, c3_ct.csv, boards_c3.csv')

# ---- Dabao board logs (data/raw/dabao, from validation/11_dabao_board.sh) ----
db = raw / 'dabao'
if db.is_dir():
    def dlines(p):
        return p.read_bytes().decode('utf-8', 'replace').replace('\r', '').splitlines()

    bench_db, fp_db, ct_db = [], [], []
    # The Dabao builds use the one-limb (fios) kernels by default; the
    # operand-cached runs in data/raw/dabao-opcache are a comparison only.
    def dlogs(pattern):
        return sorted(db.glob(pattern), key=lambda p: int(p.stem.split('-')[1]))
    for p in dlogs('bench-*.log'):
        size = int(p.stem.split('-')[1])
        vals, iters = {}, None
        for l in dlines(p):
            if (m := re.match(r'(keygen|shared)_(min|max|avg):\s*(\d+)', l)):
                vals.setdefault(m.group(1), {})[m.group(2)] = int(m.group(3))
            elif (m := re.match(r'iterations: (\d+)', l)):
                iters = int(m.group(1))
        for op in ('keygen', 'shared'):
            v = vals.get(op, {})
            if len(v) == 3:
                bench_db.append({'board': 'Dabao', 'size': size, 'op': op, 'iterations': iters,
                                 'min': v['min'], 'max': v['max'], 'avg': v['avg'], 'mhz': 350,
                                 'source': 'data/raw/%s/%s' % (p.parent.name, p.name)})
    for p in dlogs('fp-*.log'):
        size = int(p.stem.split('-')[1])
        ct = {}
        for l in dlines(p):
            if (m := re.match(r'(fp_\w+)\s+(\d+) ticks / (\d+)', l)):
                fp_db.append({'size': size, 'op': m.group(1),
                              'cycles': round(int(m.group(2)) / int(m.group(3)), 1)})
            elif (m := re.match(r'ct (fp_\w+) (\S+)\s+n=(\d+) min (\d+)', l)):
                ct.setdefault(m.group(1, 2), {}).update(n=int(m.group(3)), min=int(m.group(4)))
            elif (m := re.match(r'ct (fp_\w+) (\S+)\s+(max|sum|sumsq) (\d+)', l)):
                ct.setdefault(m.group(1, 2), {})[m.group(3)] = int(m.group(4))
        for v in ct.values():
            n = v['n']
            v['mean'] = v['sum'] / n
            v['var'] = max(v['sumsq'] / n - v['mean'] ** 2, 0.0) * n / (n - 1)
        for (op, cls), v in ct.items():
            r = ct[(op, 'random')]
            se = ((v['var'] / v['n']) + (r['var'] / r['n'])) ** 0.5
            t = 0.0 if cls == 'random' else ((v['mean'] - r['mean']) / se if se else 0.0)
            ct_db.append({'size': size, 'op': op, 'class': cls, 'n': v['n'], 'min': v['min'],
                          'max': v['max'], 'mean': round(v['mean'], 4), 't': round(t, 3)})
    write('boards_dabao.csv', bench_db, ['board', 'size', 'op', 'iterations', 'min', 'max', 'avg',
                                         'mhz', 'source'])
    write('dabao_fp.csv', fp_db, ['size', 'op', 'cycles'])
    write('dabao_ct.csv', ct_db, ['size', 'op', 'class', 'n', 'min', 'max', 'mean', 't'])
    print('wrote boards_dabao.csv, dabao_fp.csv, dabao_ct.csv')
