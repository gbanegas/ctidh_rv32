#!/usr/bin/env python3
"""
mktables.py — generate paper/tables/*.tex from paper/data/*.csv.

    python3 paper/scripts/mktables.py paper/data paper/tables
"""

import csv
import re
import sys
from collections import defaultdict
from pathlib import Path

data, out = Path(sys.argv[1]), Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
SIZES = [511, 512, 1024, 2048]


def rows(name):
    with open(data / name) as f:
        return list(csv.DictReader(f))


def n(x):
    return r'\num{%s}' % x


def sci(x, digits=2):
    x = float(x)
    e = len(str(int(x))) - 1
    return r'\num{%.*fe%d}' % (digits, x / 10 ** e, e)


def kib(b):
    return r'\num{%.1f}' % (int(b) / 1024)


# tables whose columns the paper separates with vertical rules
RULED = {'action', 'codesize', 'fp', 'nike', 'stack', 'ablation'}


def emit(name, body):
    if name in RULED:
        body = re.sub(r'\\begin\{tabular\}\{([a-z]+)\}',
                      lambda m: r'\begin{tabular}{%s}' % '|'.join(m[1]), body, count=1)
    (out / (name + '.tex')).write_text(body + '\n')


# ---- parameters ----------------------------------------------------------
# (The security levels are discussed in the text, Section 2.3.)
lines = [r'\begin{tabular}{lrrrrrrr}', r'\toprule',
         r'Set & $\log_2 p$ & $N$ & primes & batches & $|\mathcal K|$ & sk (B) & pk (B) \\', r'\midrule']
for r in rows('params.csv'):
    lines.append(r'CTIDH-%s & %s & %s & %s & %s & $2^{%s}$ & %s & %s \\' % (
        r['size'], r['p_bits'], r['limbs'], r['primes'], r['batches'],
        r['keyspace_log2'], r['sk_bytes'], r['pk_bytes']))
lines += [r'\bottomrule', r'\end{tabular}']
emit('params', '\n'.join(lines))

# ---- field operations ----------------------------------------------------
fp = defaultdict(dict)
for r in rows('qemu_fp.csv'):
    fp[(int(r['size']), r['op'])][r['backend']] = int(r['instructions'])
ops = [('fp_mul3', 'mul'), ('fp_sq1', 'sq'), ('fp_add3', 'add'), ('fp_sub3', 'sub'),
       ('fp_cswap', 'cswap'), ('fp_inv', 'inv'), ('fp_sqrt', 'sqrt')]
primes = [(511, '511-bit ($N=16$)'), (1024, '1020-bit ($N=32$)'), (2048, '2047-bit ($N=64$)')]
lines = [r'\begin{tabular}{l' + 'rrr' * len(primes) + '}', r'\toprule',
         ' & ' + ' & '.join(r'\multicolumn{3}{c}{%s}' % t for _, t in primes) + r' \\',
         ''.join(r'\cmidrule(lr){%d-%d}' % (2 + 3 * i, 4 + 3 * i) for i in range(len(primes))),
         'op & ' + ' & '.join(['C', 'asm', r'$\times$'] * len(primes)) + r' \\', r'\midrule']
for op, label in ops:
    cells = []
    for s, _ in primes:
        c, a = fp[(s, op)]['c'], fp[(s, op)]['asm']
        cells += [n(c), n(a), '%.2f' % (c / a)]
    lines.append(label + ' & ' + ' & '.join(cells) + r' \\')
lines += [r'\bottomrule', r'\end{tabular}']
emit('fp', '\n'.join(lines))

# ---- group action ---------------------------------------------------------
act = {(int(r['size']), r['backend']): r for r in rows('qemu_action.csv')}
lines = [r'\begin{tabular}{lrrrrrrr}', r'\toprule',
         r'Set & C & asm & $\times$ & mul+sq & sq & add/sub & stack (KiB) \\', r'\midrule']
for s in SIZES:
    c, a = act[(s, 'c')], act[(s, 'asm')]
    ci, ai = int(c['action_instructions']), int(a['action_instructions'])
    lines.append(r'CTIDH-%d & %s & %s & %.2f & %s & %s & %s & %s \\' % (
        s, sci(ci), sci(ai), ci / ai, n(a['mulsq']), n(a['sq']), n(a['addsub']), kib(a['stack_bytes'])))
lines += [r'\bottomrule', r'\end{tabular}']
emit('action', '\n'.join(lines))

# ---- stack progression ------------------------------------------------------
# upstream and final are measured on the current tree (05_collect.sh);
# the intermediate stages were recorded during development.
stages = ['upstream', 'compact', 'scoped', 'karatsuba', 'aprecomp6']
prog = defaultdict(dict)
for r in rows('qemu_stack_upstream.csv'):
    prog['upstream'][int(r['size'])] = int(r['bytes'])
for r in rows('stack_intermediate.csv'):
    prog[r['stage']][int(r['size'])] = int(r['bytes'])
for (s, be), r in act.items():
    if be == 'asm':
        prog['aprecomp6'][s] = int(r['stack_bytes'])
psizes = sorted(prog['compact'])
labels = {
    'upstream': 'upstream layout',
    'compact': '+ compact point table (1)',
    'scoped': '+ scoping, sharing, in-place (2,3,6)',
    'karatsuba': '+ Karatsuba in output (5)',
    'aprecomp6': '+ 6 of 8 coefficients (4)',
}
lines = [r'\begin{tabular}{l' + 'r' * len(psizes) + '}', r'\toprule',
         'Layout & ' + ' & '.join('CTIDH-%d' % s for s in psizes) + r' \\', r'\midrule']
for st in stages:
    lines.append(labels.get(st, st) + ' & ' + ' & '.join(n(prog[st][s]) for s in psizes) + r' \\')
first, last = stages[0], stages[-1]
lines.append(r'\midrule')
lines.append('reduction & ' + ' & '.join(r'%.1f$\times$' % (prog[first][s] / prog[last][s]) for s in psizes) + r' \\')
lines += [r'\bottomrule', r'\end{tabular}']
emit('stack', '\n'.join(lines))

# ---- fit on boards -----------------------------------------------------------
fit = defaultdict(dict)
for r in rows('fit.csv'):
    fit[r['board']][int(r['size'])] = int(r['free_bytes'])
peak = {s: int(act[(s, 'asm')]['stack_bytes']) for s in SIZES}
up = {s: prog[first].get(s) for s in SIZES}
lines = [r'\begin{tabular}{lrrr}', r'\toprule',
         r'Set & Dabao free & QEMU peak & QEMU upstream \\', r'\midrule']
for s in SIZES:
    lines.append(r'CTIDH-%d & %s & %s & %s \\' % (
        s, n(fit['dabao'][s]), n(peak[s]), n(up[s]) if up[s] else '--'))
lines += [r'\bottomrule', r'\end{tabular}']
emit('fit', '\n'.join(lines))

# ---- NIKE --------------------------------------------------------------------
nk = defaultdict(list)
for r in rows('qemu_nike.csv'):
    nk[(int(r['size']), r['op'])].append(int(r['instructions']))
lines = [r'\begin{tabular}{lrrr}', r'\toprule',
         r'Set & keygen & shared & shared/keygen \\', r'\midrule']
for s in SIZES:
    k, sh = nk[(s, 'keygen')][0], nk[(s, 'shared')][0]
    lines.append(r'CTIDH-%d & %s & %s & %.2f \\' % (s, sci(k), sci(sh), sh / k))
lines += [r'\bottomrule', r'\end{tabular}']
emit('nike', '\n'.join(lines))

# ---- code size ---------------------------------------------------------------
cs = {int(r['size']): r for r in rows('codesize.csv')}
lines = [r'\begin{tabular}{lrr}', r'\toprule', r'Set & field asm (B) & library \code{.text} (B) \\', r'\midrule']
for s in SIZES:
    lines.append(r'CTIDH-%d & %s & %s \\' % (s, n(cs[s]['asm_text']), n(cs[s]['lib_text'])))
lines += [r'\bottomrule', r'\end{tabular}']
emit('codesize', '\n'.join(lines))

# ---- ESP32-C3 ----------------------------------------------------------------
def opt_rows(name):
    p = data / name
    return rows(name) if p.exists() and p.stat().st_size > 0 else []

pipe = {r['kernel']: float(r['cycles_per_iter']) for r in opt_rows('c3_pipeline.csv')}
if pipe:
    base = pipe['add_indep'] - 16          # loop overhead (addi + taken branch)
    spec = [('add, sltu', 'add_dep', 16),
            ('mul', 'mul_dep', 16),
            ('mulhu', 'mulhu_indep', 16),
            ('mul + mulhu pair', 'mul_mulhu', 8),
            ('lw', 'lw_indep', 16),
            ('lw + immediate use', 'lw_use0', 8),
            ('sw', 'sw', 16),
            ('CIOS limb step (9 insns.)', 'limb_step', None)]
    lines = [r'\begin{tabular}{lr}', r'\toprule', r'Instruction pattern & cycles \\', r'\midrule']
    for label, k, cnt in spec:
        if cnt is None:
            v = pipe[k] - base - 7         # 7 padding adds
        else:
            v = (pipe[k] - base) / cnt
        lines.append(r'%s & \num{%.1f} \\' % (label, v))
    lines += [r'\bottomrule', r'\end{tabular}']
    emit('c3pipe', '\n'.join(lines))

c3fp = defaultdict(dict)
for r in opt_rows('c3_fp.csv'):
    c3fp[(int(r['size']), r['op'])][r['backend']] = int(r['cycles'])
if c3fp:
    lines = [r'\begin{tabular}{l|l|r|r|r}', r'\toprule',
             r'Prime & operation & asm & RSA accel. & $\times$ \\', r'\midrule']
    for s, label in ((511, '511-bit'), (1024, '1020-bit'), (2048, '2047-bit')):
        for op, ol in (('fp_mul3', 'mul'), ('fp_mul4', 'mul, 3 inputs'), ('fp_sq1', 'sq'),
                       ('fp_add3', 'add'), ('fp_inv', 'inv')):
            v = c3fp.get((s, op), {})
            a, h = v.get('asm'), v.get('hw')
            lines.append(r'%s & %s & %s & %s & %s \\' % (
                label if op == 'fp_mul3' else '', ol, n(a) if a else '--', n(h) if h else '--',
                '%.2f' % (a / h) if a and h else '--'))
        lines.append(r'\midrule' if s != 2048 else r'\bottomrule')
    lines.append(r'\end{tabular}')
    emit('c3fp', '\n'.join(lines))

ct = opt_rows('c3_ct.csv')
if ct:
    classes = ('zero', 'one', 'p-1', 'fixed', 'random', 'small', 'low')
    have = [c for c in classes if any(r['class'] == c for r in ct)]
    hast = any(r.get('t') not in (None, '') for r in ct)
    heads = {'zero': '$0$', 'one': r'$R\bmod p$', 'p-1': '$p-1$', 'fixed': 'fixed',
             'random': 'random', 'small': '$1$', 'low': 'low'}
    lines = [r'\begin{tabular}{lll' + 'r' * (len(have) + hast) + '}', r'\toprule',
             'Prime & back end & op & ' + ' & '.join(heads[c] for c in have)
             + (r' & max $|t|$' if hast else '') + r' \\', r'\midrule']
    by = defaultdict(dict)
    for r in ct:
        by[(int(r['size']), r['backend'], r.get('op') or 'fp_mul3')][r['class']] = r
    for (s, be, op) in sorted(by):
        cells = []
        for cls in have:
            r = by[(s, be, op)].get(cls)
            if not r:
                cells.append('--')
            elif r['min'] == r['max']:
                cells.append('%s' % r['min'])
            else:
                cells.append('%s--%s' % (r['min'], r['max']))
        if hast:
            # A constant observed cycle count has zero sample variance, so
            # Welch's statistic has a zero denominator and is undefined.
            samples = list(by[(s, be, op)].values())
            identical = all(r['min'] == r['max'] for r in samples)
            if identical and len({r['min'] for r in samples}) == 1:
                cells.append(r'$\text{--}$')
            else:
                valid = [abs(float(r['t'])) for r in samples if r.get('t') not in (None, '')]
                cells.append('%.2f' % max(valid) if valid else r'$\text{--}$')
        lines.append(r'%s & %s & \texttt{%s} & %s \\' % ({1024: '1020-bit', 2048: '2047-bit'}.get(s, '511-bit'),
                                             'RSA accel.' if be == 'hw' else 'asm',
                                             op.replace('_', r'\_'), ' & '.join(cells)))
    lines += [r'\bottomrule', r'\end{tabular}']
    # Compact form when, in every row, all classes lie within one range of
    # at most one cycle: print that range once (overall min--max).
    rows_ = sorted(by)
    def span(k):
        rs = list(by[k].values())
        return min(int(r['min']) for r in rs), max(int(r['max']) for r in rs)
    if hast and rows_ and all(span(k)[1] - span(k)[0] <= 1 for k in rows_):
        body = [l for l in lines if l[:1].isdigit()]
        lines = [r'\begin{tabular}{l|l|l|r|r}', r'\toprule',
                 r'Prime & back end & op & cycles, all %d classes & max $|t|$ \\' % len(have),
                 r'\midrule']
        for k, l in zip(rows_, body):
            c = [x.strip() for x in l.rstrip(' \\').split('&')]
            lo, hi = span(k)
            lines.append(' & '.join(c[:3] + ['%d' % lo if lo == hi else '%d--%d' % (lo, hi), c[-1]]) + r' \\')
        lines += [r'\bottomrule', r'\end{tabular}']
    emit('c3ct', '\n'.join(lines))

# ---- boards ------------------------------------------------------------------
# Dabao rows from data/raw/dabao (final tree) replace the hand-copied ones in
# boards.csv, size by size.
db_rows = opt_rows('boards_dabao.csv')
db_sizes = {r['size'] for r in db_rows}
br = [r for r in rows('boards.csv') if not r['board'].startswith('ESP32-C3')
      and not (r['board'] == 'Dabao' and r['size'] in db_sizes)]
br = br + db_rows + [r for r in opt_rows('boards_c3.csv')
                     if r['board'] != 'ESP32-C3 (RSA accel.)']
board_order = {'Dabao': 0, 'ESP32-C3 (asm)': 1, 'ESP32-C3 (RSA accel., 3-input)': 2}
br.sort(key=lambda r: (board_order.get(r['board'], 3), int(r['size']),
                       0 if r['op'] == 'keygen' else 1))
lines = [r'\begin{tabular}{lllrrrr}', r'\toprule',
         r'Board & Set & op & $n$ & cycles (avg) & min--max & time (s) \\', r'\midrule']
for r in br:
    if r['avg']:
        lines.append(r'%s & CTIDH-%s & %s & %s & %s & %s--%s & %s \\' % (
            r['board'], r['size'], r['op'], r['iterations'], sci(r['avg']), sci(r['min']), sci(r['max']),
            r'\num{%.1f}' % (int(r['avg']) / (float(r['mhz']) * 1e6))))
    else:
        lines.append(r'%s & CTIDH-%s & %s & \multicolumn{4}{c}{--} \\' % (
            r['board'], r['size'], r['op']))
lines += [r'\bottomrule', r'\end{tabular}']
emit('boards', '\n'.join(lines))
# ---- ablation: dedicated squaring, cost-tuned step tables -----------------------
ab = {(int(r['size']), r['variant']): r for r in opt_rows('ablation.csv')}
if ab:
    c3w = {}
    for r in opt_rows('c3_fp.csv'):
        if r['backend'] == 'hw':
            c3w[(int(r['size']), r['op'])] = int(r['cycles'])

    def c3cost(s, r):
        """field-op cycles of one action on the C3 RSA build (c3hw model)"""
        k = 511 if s == 512 else s
        w = [c3w.get((k, o)) for o in ('fp_mul3', 'fp_sq1', 'fp_add3', 'fp_sub3')]
        if None in w:
            return None
        m, q, a = int(r['mulsq']), int(r['sq']), int(r['addsub'])
        return w[0] * (m - q) + w[1] * q + (w[2] + w[3]) / 2 * a

    def pct(new, old):
        if new is None or not old:
            return '--'
        v = round(100 * (new - old) / old, 2)
        return r'$%+.2f\%%$' % (v if v else 0.0)    # no "-0.00" 

    lines = [r'\begin{tabular}{lrrrrrr}', r'\toprule',
             r' & \multicolumn{3}{c}{squaring (instructions)} & kernels & \multicolumn{2}{c}{step tables} \\',
             r'\cmidrule(lr){2-4}\cmidrule(lr){5-5}\cmidrule(lr){6-7}',
             r'Set & shared & dedicated & $\Delta$ & op.\ caching & rv32 tuned & C3 tuned \\', r'\midrule']
    for s in SIZES:
        sh, de = ab.get((s, 'sq-shared')), ab.get((s, 'steps-tunemults'))
        if not (sh and de):
            continue
        rv, hw = ab.get((s, 'steps-costrv32')), ab.get((s, 'steps-costc3hw'))
        fi = ab.get((s, 'kern-fios')) if s > 512 else None   # 16 limbs: no change
        a_sh, a_de = int(sh['action_instructions']), int(de['action_instructions'])
        lines.append(r'CTIDH-%d & %s & %s & %s & %s & %s & %s \\' % (
            s, sci(a_sh), sci(a_de), pct(a_de, a_sh),
            pct(a_de, int(fi['action_instructions'])) if fi else '--',
            pct(int(rv['action_instructions']), a_de) if rv else '--',
            pct(c3cost(s, hw), c3cost(s, de)) if hw else '--'))
    lines += [r'\bottomrule', r'\end{tabular}']
    emit('ablation', '\n'.join(lines))

# ---- Table 8: accelerator timing classes (data/raw/c3-ct-fullrange) ------------
sys.path.insert(0, str(Path(__file__).resolve().parent))
from ct_stats import parse as ct_parse, stats as ct_var
from statistics import NormalDist
ctdir = data / 'raw' / 'c3-ct-fullrange'
if ctdir.is_dir():
    Z = NormalDist().inv_cdf(1 - 0.05 / (2 * 54))     # Bonferroni, 54 comparisons
    lines = [r'\begin{tabular}{@{}l@{\;\;}l@{\;\;}c@{\;\;}r@{\;\;}c@{\;\;}l@{\;\;}r@{}}', r'\toprule',
             r'$p$ & Op & Range & Mean & S.d. & $\Delta$ & $|t|$ \\', r'\midrule']
    for size, bits in ((511, 511), (1024, 1020), (2048, 2047)):
        first = True
        for op, classes in ct_parse(str(ctdir / ('ct-hw-%d.log' % size))).items():
            mr, vr = ct_var(classes['random']); nr = classes['random']['n']
            lo = min(d['min'] for d in classes.values()); hi = max(d['max'] for d in classes.values())
            mean = sum(d['sum'] for d in classes.values()) / sum(d['n'] for d in classes.values())
            sds = [ct_var(d)[1] ** 0.5 for d in classes.values()]
            delta = tmax = 0.0
            for c, d in classes.items():
                if c != 'random':
                    m, v = ct_var(d); se = (v / d['n'] + vr / nr) ** 0.5
                    delta = max(delta, abs(m - mr) + Z * se)
                    tmax = max(tmax, abs(m - mr) / se if se else 0.0)
            dcell = r'${<}10^{-4}$' if delta < 5e-5 else '%.4f' % delta
            lines.append(r'%s & \code{%s} & %d--%d & %.3f & %.3f--%.3f & %s & %.2f \\' % (
                bits if first else '', op.replace('fp_', ''), lo, hi, mean, min(sds), max(sds), dcell, tmax))
            first = False
    lines += [r'\bottomrule', r'\end{tabular}']
    emit('ctstats', '\n'.join(lines))

# ---- Table 12: stack painting of the accelerated C3 benchmark ------------------
# data/raw/c3-gcc15-opcache/stackp-hw-<size>.log.  bench_nike.c paints from
# 256 bytes below the stack pointer down to 768 bytes above the end of .bss:
# painted = (sp - end) - 1024 bytes.
sdir = data / 'raw' / 'c3-gcc15-opcache'
if sdir.is_dir():
    lines = [r'\begin{tabular}{lrrrrr}', r'\toprule',
             r'Set & $n$ & Free & Painted & Used & Untouched \\', r'\midrule']
    for size in SIZES:
        v = {}
        for l in (sdir / ('stackp-hw-%d.log' % size)).read_text(errors='replace').splitlines():
            m = re.match(r'(iterations|stack_painted_bytes|stack_used_in_paint_bytes|stack_untouched_bytes): (\d+)', l.strip())
            if m:
                v[m[1]] = int(m[2])
        lines.append(r'CTIDH-%d & %d & \num{%d} & \num{%d} & \num{%d} & \num{%d} \\' % (
            size, v['iterations'], v['stack_painted_bytes'] + 1024, v['stack_painted_bytes'],
            v['stack_used_in_paint_bytes'], v['stack_untouched_bytes']))
    lines += [r'\bottomrule', r'\end{tabular}']
    emit('c3benchstack', '\n'.join(lines))

# ---- Table 14: operand caching on the Dabao (data/raw/dabao, dabao-opcache) -----
def dabao_vals(d, size):
    v = {}
    for l in (data / 'raw' / d / ('fp-%d.log' % size)).read_text(errors='replace').splitlines():
        m = re.match(r'(fp_mul3|fp_sq1)\s+(\d+) ticks / (\d+)', l.strip())
        if m:
            v[m[1]] = int(m[2]) / int(m[3])
        m = re.match(r'action\s+(\d+) ticks', l.strip())
        if m:
            v['action'] = int(m[1])
    for l in (data / 'raw' / d / ('bench-%d.log' % size)).read_text(errors='replace').splitlines():
        m = re.match(r'(keygen|shared)_avg: (\d+)', l.strip())
        if m:
            v[m[1]] = int(m[2])
    return v


if (data / 'raw' / 'dabao-opcache').is_dir():
    lines = [r'\begin{tabular}{l|l|r|r|r}', r'\toprule',
             r'Set & operation & one limb & op.\ caching & change \\', r'\midrule']
    names = (('fp_mul3', r'\code{fp\_mul3}'), ('fp_sq1', r'\code{fp\_sq1}'),
             ('action', 'action, fixed key'), ('keygen', 'key generation'), ('shared', 'shared secret'))
    for size in (1024, 2048):
        a, b = dabao_vals('dabao', size), dabao_vals('dabao-opcache', size)
        for k, (key, label) in enumerate(names):
            fmt = (lambda x: r'\num{%d}' % round(x)) if key.startswith('fp_') else (lambda x: sci(x))
            lines.append(r'%s & %s & %s & %s & $%+.1f\%%$ \\' % (
                'CTIDH-%d' % size if k == 0 else '', label, fmt(a[key]), fmt(b[key]),
                100 * (b[key] - a[key]) / a[key]))
        lines.append(r'\midrule' if size == 1024 else r'\bottomrule')
    lines.append(r'\end{tabular}')
    emit('dabaoopc', '\n'.join(lines))

print('tables written to', out)
