#!/usr/bin/env python3
"""
mkfigures.py — paper figures from data/*.csv (PDF, for \\includegraphics).

    python3 scripts/mkfigures.py data paper/figures

  stack.pdf     peak stack of one action: upstream layout vs. this work,
                with the ESP32-C3's free RAM after the image
  c3time.pdf    one action on the ESP32-C3 at 160 MHz, split by field
                operation (cycles = operation count x measured cycles per
                operation; "other" = measured total - their sum), assembly
                vs. RSA accelerator
  mulscale.pdf  cycles per field multiplication on the ESP32-C3 vs. prime
                size, assembly vs. RSA accelerator (log-log)

  boards.pdf    mean key-generation time per board and parameter set
  actions.pdf   single accelerated actions on the ESP32-C3: cycles against
                accelerator calls, fixed vs. random key (whole-action test)
  c3call.pdf    one accelerator call: (a) its phases, (b) completion time
                when software runs between start and first poll
  c3split.pdf   one action with a fixed key on the ESP32-C3, assembly vs.
                accelerator, split into multiplications (peripheral
                computing / transfers and call) and everything else

Colours: categorical slots 1-3 of the reference palette (blue, orange,
aqua) in fixed order, a neutral grey for baselines and "other"; text in
ink colours, never in series colours.  Sized for an LNCS text block
(122 mm).
"""
import csv
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt  # noqa: E402

data, out = Path(sys.argv[1]), Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)

BLUE, ORANGE, AQUA = '#2a78d6', '#eb6834', '#1baf7a'
GREY = '#a8a7a0'
INK, INK2, GRID = '#0b0b0b', '#52514e', '#e3e2dd'
W = 122 / 25.4                                   # LNCS text width, inches
MHZ = 160e6

plt.rcParams.update({
    'font.family': 'serif', 'font.serif': ['STIX Two Text', 'STIXGeneral', 'DejaVu Serif'],
    'mathtext.fontset': 'stix', 'font.size': 8, 'axes.titlesize': 8,
    'axes.labelsize': 8, 'xtick.labelsize': 7.5, 'ytick.labelsize': 7.5,
    'legend.fontsize': 7.5, 'axes.edgecolor': INK2, 'axes.labelcolor': INK,
    'xtick.color': INK2, 'ytick.color': INK2, 'text.color': INK,
    'axes.linewidth': 0.6, 'xtick.major.width': 0.6, 'ytick.major.width': 0.6,
    'axes.spines.top': False, 'axes.spines.right': False,
    'pdf.fonttype': 42, 'savefig.bbox': 'tight', 'savefig.pad_inches': 0.02,
})


def rows(name):
    with open(data / name) as f:
        return list(csv.DictReader(f))


def grid(ax, axis='y'):
    ax.grid(axis=axis, color=GRID, linewidth=0.6)
    ax.set_axisbelow(True)


SIZES = [511, 1024, 2048]

# ---- stack.pdf ---------------------------------------------------------------
up = {int(r['size']): int(r['bytes']) for r in rows('qemu_stack_upstream.csv')}
ours = {int(r['size']): int(r['stack_bytes']) for r in rows('qemu_action.csv')
        if r['backend'] == 'asm'}
free = {int(r['size']): int(r['free_bytes']) for r in rows('fit.csv') if r['board'] == 'esp32c3'}
fig, ax = plt.subplots(figsize=(W, 2.1))
bw, gap = 0.36, 0.03
for i, s in enumerate(SIZES):
    for k, (v, col) in enumerate(((up[s], GREY), (ours[s], BLUE))):
        x = i + (k - 0.5) * (bw + gap)
        ax.bar(x, v / 1024, bw, color=col, linewidth=0)
        if v / 1024 < free[s] / 1024 < v / 1024 + 45:   # rule just above: label inside
            ax.text(x, v / 1024 - 12, '%.0f' % (v / 1024), ha='center', va='top',
                    fontsize=7, color='white')
        else:
            ax.text(x, v / 1024 + 12, '%.0f' % (v / 1024), ha='center', va='bottom',
                    fontsize=7, color=INK)
    # free RAM on the C3 after this image: a short rule across the group
    f = free[s] / 1024
    ax.plot([i - bw - gap, i + bw + gap], [f, f], color=INK2, linewidth=0.9,
            linestyle=(0, (3, 2)))
ax.text(len(SIZES) - 1 + bw + 0.06, free[2048] / 1024, 'ESP32-C3\nfree RAM',
        va='center', ha='left', fontsize=7, color=INK2)
ax.set_xticks(range(len(SIZES)), ['CTIDH-%d' % s for s in SIZES])
ax.set_xlim(-0.6, len(SIZES) - 0.15)
ax.set_ylabel('peak stack of one action (KiB)')
ax.set_ylim(0, max(up.values()) / 1024 * 1.12)
grid(ax)
ax.tick_params(axis='x', length=0)
ax.legend(handles=[plt.Rectangle((0, 0), 1, 1, color=GREY), plt.Rectangle((0, 0), 1, 1, color=BLUE)],
          labels=['upstream layout', 'this work'], loc='upper left', frameon=False)
fig.savefig(out / 'stack.pdf')
plt.close(fig)

# ---- c3time.pdf ----------------------------------------------------------------
fpc = {(int(r['size']), r['backend'], r['op']): int(r['cycles']) for r in rows('c3_fp.csv')}
act = {(int(r['size']), r['backend']): r for r in rows('c3_action.csv')}
parts = [('multiplication', BLUE), ('squaring', ORANGE), ('add/sub', AQUA), ('other', GREY)]
fig, axes = plt.subplots(1, 3, figsize=(W, 1.55), gridspec_kw={'wspace': 0.32})
for ax, s in zip(axes, SIZES):
    for j, be in enumerate(('asm', 'hw')):
        a = act[(s, be)]
        m, q, n = int(a['mulsq']), int(a['sq']), int(a['addsub'])
        tot = int(a['action_cycles'])
        seg = [(m - q) * fpc[(s, be, 'fp_mul3')], q * fpc[(s, be, 'fp_sq1')],
               n * (fpc[(s, be, 'fp_add3')] + fpc[(s, be, 'fp_sub3')]) / 2]
        seg.append(tot - sum(seg))
        y, left = 1 - j, 0.0
        for (name, col), c in zip(parts, seg):
            ax.barh(y, c / MHZ, 0.62, left=left, color=col, linewidth=0,
                    edgecolor='white')
            left += c / MHZ
        ax.text(left + 0.02 * ax.get_xlim()[1], y, '%.1f s' % (tot / MHZ), va='center',
                ha='left', fontsize=7, color=INK)
    xmax = int(act[(s, 'asm')]['action_cycles']) / MHZ
    ax.set_xlim(0, xmax * 1.32)
    ax.set_yticks([1, 0], ['asm', 'RSA acc.'] if s == SIZES[0] else ['', ''])
    ax.tick_params(axis='y', length=0)
    ax.set_title('CTIDH-%d' % s, loc='left', color=INK)
    ax.set_xlabel('seconds')
    grid(ax, 'x')
    ax.spines['left'].set_visible(False)
fig.legend(handles=[plt.Rectangle((0, 0), 1, 1, color=c) for _, c in parts],
           labels=[n for n, _ in parts], loc='lower center', ncol=4, frameon=False,
           bbox_to_anchor=(0.5, 1.0), handlelength=1.2, columnspacing=1.4)
fig.savefig(out / 'c3time.pdf')
plt.close(fig)

# ---- mulscale.pdf -----------------------------------------------------------------
bits = {511: 511, 1024: 1020, 2048: 2047}
fig, ax = plt.subplots(figsize=(W * 0.62, 1.9))
for be, col, name in (('asm', ORANGE, 'assembly'), ('hw', BLUE, 'RSA accelerator')):
    xs = [bits[s] for s in SIZES]
    ys = [fpc[(s, be, 'fp_mul3')] for s in SIZES]
    ax.plot(xs, ys, color=col, linewidth=2, marker='o', markersize=4.5,
            markeredgecolor='white', markeredgewidth=0.8, label=name)
    for x, yv in zip(xs, ys):
        ax.text(x, yv * (1.22 if be == 'asm' else 0.70), '{:,}'.format(yv), ha='center',
                va='bottom' if be == 'asm' else 'top', fontsize=6.5, color=INK2)
ax.set_xscale('log', base=2)
ax.set_yscale('log')
ax.set_xticks(list(bits.values()), ['511', '1020', '2047'])
ax.minorticks_off()
ax.set_xlabel('bits of $p$')
ax.set_ylabel('cycles per $\\mathbb{F}_p$ multiplication')
ax.set_ylim(700, 400000)
grid(ax)
ax.legend(loc='upper left', frameon=False)
fig.savefig(out / 'mulscale.pdf')
plt.close(fig)

SETS = [511, 512, 1024, 2048]
CALLCOST = {}                                    # mean cycles per call, Table c3ct (all classes)
for r in rows('c3_ct.csv'):
    if r['backend'] == 'hw':
        CALLCOST.setdefault((int(r['size']), r['op']), []).append(float(r['mean']))
CALLCOST = {k: sum(v) / len(v) for k, v in CALLCOST.items()}


def raw(path):
    return (data / 'raw' / path).read_text(errors='ignore').splitlines()


# ---- boards.pdf --------------------------------------------------------------
kg = {}
for name in ('boards_dabao.csv', 'boards_c3.csv'):
    for r in rows(name):
        if r['op'] == 'keygen':
            kg[(r['board'], int(r['size']))] = int(r['avg']) / (float(r['mhz']) * 1e6)
series = [('Dabao', 'Dabao, 350 MHz', GREY), ('ESP32-C3 (asm)', 'ESP32-C3, assembly', ORANGE),
          ('ESP32-C3 (RSA accel., 3-input)', 'ESP32-C3, accelerator', BLUE)]
fig, ax = plt.subplots(figsize=(W, 2.0))
bw = 0.26
for i, s in enumerate(SETS):
    for k, (b, _, col) in enumerate(series):
        x = i + (k - 1) * bw
        v = kg.get((b, s))
        if v is None:
            ax.text(x, 1.15, 'n/a', ha='center', va='bottom', fontsize=6.5, color=INK2)
            continue
        ax.bar(x, v, bw * 0.92, color=col, linewidth=0)
        ax.text(x, v * 1.08, ('%.0f' if v >= 10 else '%.1f') % v, ha='center', va='bottom',
                fontsize=6.5, color=INK)
ax.set_yscale('log')
ax.set_ylim(1, 600)
ax.set_xticks(range(len(SETS)), ['CTIDH-%d' % s for s in SETS])
ax.tick_params(axis='x', length=0)
ax.set_ylabel('key generation (s)')
grid(ax)
ax.legend(handles=[plt.Rectangle((0, 0), 1, 1, color=c) for _, _, c in series],
          labels=[l for _, l, _ in series], loc='lower center', bbox_to_anchor=(0.5, 1.0),
          frameon=False, ncol=3)
fig.savefig(out / 'boards.pdf')
plt.close(fig)

# ---- actions.pdf --------------------------------------------------------------
fig, axes = plt.subplots(1, 4, figsize=(W, 1.75), gridspec_kw={'wspace': 0.42})
for ax, s in zip(axes, SETS):
    pts = {'R': [], 'F': []}
    for line in raw('c3-resident-y/act-hw-%d.log' % s):
        f = line.split()
        if len(f) == 4 and f[0] == 'actct':
            pts[f[1]].append((int(f[3]) / 1e3, int(f[2]) / MHZ))
    for key, col, mk, lab in (('R', BLUE, 'o', 'random key'), ('F', ORANGE, 'x', 'fixed key')):
        xs, ys = zip(*pts[key])
        ax.scatter(xs, ys, s=7 if mk == 'o' else 9, marker=mk, color=col, linewidths=0.7,
                   facecolors='none' if mk == 'o' else col, label=lab, zorder=3)
    ax.set_title('CTIDH-%d (%d)' % (s, len(pts['R']) + len(pts['F'])), loc='left', color=INK)
    ax.set_xlabel('calls ($10^3$)')
    ax.locator_params(axis='both', nbins=3)
    grid(ax, 'both')
axes[0].set_ylabel('seconds')
fig.legend(*axes[0].get_legend_handles_labels(), loc='lower center', ncol=2, frameon=False,
           bbox_to_anchor=(0.5, 1.0))
fig.savefig(out / 'actions.pdf')
plt.close(fig)

# ---- c3call.pdf ------------------------------------------------------------------
BITS = {511: '511-bit', 1024: '1020-bit', 2048: '2047-bit'}
ph, ov = {}, {}
for s in SIZES:
    for line in raw('c3-rsa-phases/phases-%d.log' % s):
        f = line.split()
        if len(f) >= 5 and f[0] == 'ph' and f[2] == 'min':
            ph[(s, f[1])] = float(f[5])
        if len(f) == 10 and f[0] == 'ov' and f[1] == 'alu':
            ov.setdefault(s, []).append((int(f[5]), int(f[9])))
fig, (a1, a2) = plt.subplots(1, 2, figsize=(W, 1.75), gridspec_kw={'width_ratios': [1.35, 1], 'wspace': 0.55})
segs = [('write', 'write $X,Y,Z$', ORANGE), ('start', 'start', INK2), ('wait', 'poll (CPU idle)', BLUE),
        ('read', 'read $Z$', AQUA)]
for j, s in enumerate(SIZES):
    tot = sum(ph[(s, k)] for k, _, _ in segs)
    left, y = 0.0, len(SIZES) - 1 - j
    for k, _, col in segs:
        w = 100 * ph[(s, k)] / tot
        a1.barh(y, w, 0.62, left=left, color=col, linewidth=0)
        left += w
    a1.text(101.5, y, '{:,}'.format(int(round(tot))), va='center', ha='left', fontsize=6.5, color=INK)
a1.set_yticks(range(len(SIZES)), [BITS[s] for s in reversed(SIZES)])
a1.tick_params(axis='y', length=0)
a1.set_xlim(0, 100)
a1.set_xlabel('share of one call (%); total cycles at right')
a1.spines['left'].set_visible(False)
a1.set_title('(a) phases of a call writing $X$, $Y$, $Z$', loc='left', color=INK)
a1.legend(handles=[plt.Rectangle((0, 0), 1, 1, color=c) for _, _, c in segs],
          labels=[l for _, l, _ in segs], loc='upper center', bbox_to_anchor=(0.5, -0.3),
          ncol=4, frameon=False, handlelength=1.0, columnspacing=0.9)
for s, col in zip(SIZES, (BLUE, ORANGE, AQUA)):
    lat = ph[(s, 'wait')]
    xs, ys = zip(*sorted(ov[s]))
    a2.plot([x / lat for x in xs], [y / lat for y in ys], color=col, linewidth=1.3,
            marker='o', markersize=2.2, label=BITS[s])
a2.plot([0, 3], [1, 1], color=GRID, linewidth=0)
a2.plot([1, 3], [1, 3], color=INK2, linewidth=0.7, linestyle=(0, (3, 2)))
a2.set_xlim(0, 3)
a2.set_ylim(0, 3.2)
a2.set_xlabel('software work / product latency')
a2.set_ylabel('completion / latency')
a2.set_title('(b) work between start and poll', loc='left', color=INK)
grid(a2, 'both')
a2.legend(loc='upper left', frameon=False, handlelength=1.2)
fig.savefig(out / 'c3call.pdf')
plt.close(fig)

# ---- c3split.pdf -----------------------------------------------------------------
# assembly costs per call: Table 15 (c3_fp.csv, mean of 200 back-to-back calls)
asmc = {(int(r['size']), r['op']): float(r['cycles']) for r in rows('c3_fp.csv') if r['backend'] == 'asm'}
fig, axes = plt.subplots(1, 3, figsize=(W, 1.5), gridspec_kw={'wspace': 0.32})
parts = [('software multiplications', ORANGE), ('peripheral computing', BLUE),
         ('transfers and call', AQUA), ('everything else', GREY)]
for ax, s in zip(axes, SIZES):
    A, H = act[(s, 'asm')], act[(s, 'hw')]
    m, q = int(A['mulsq']), int(A['sq'])
    asm_tot = int(A['action_cycles'])
    asm_mul = (m - q) * asmc[(s, 'fp_mul3')] + q * asmc[(s, 'fp_sq1')]
    calls, sq = int(H['mulsq']), int(H['sq'])
    fused = m - calls                            # each fp_mul4 replaces two products
    plain = calls - fused - sq
    hw_tot = int(H['action_cycles'])
    hw_calls = (plain * CALLCOST[(s, 'fp_mul3')] + sq * CALLCOST[(s, 'fp_sq2')]
                + fused * CALLCOST[(s, 'fp_mul4')])
    comp = calls * (ph[(s, 'start')] + ph[(s, 'wait')])
    bars = [(1, [asm_mul, 0, 0, asm_tot - asm_mul], asm_tot),
            (0, [0, comp, hw_calls - comp, hw_tot - hw_calls], hw_tot)]
    for y, seg, tot in bars:
        left = 0.0
        for (_, col), c in zip(parts, seg):
            ax.barh(y, c / MHZ, 0.62, left=left, color=col, linewidth=0)
            left += c / MHZ
    print('c3split %d: hw computing %.1f%%, transfers+call %.1f%%, other %.1f%%; asm mult %.1f%%'
          % (s, 100 * comp / hw_tot, 100 * (hw_calls - comp) / hw_tot,
             100 * (hw_tot - hw_calls) / hw_tot, 100 * asm_mul / asm_tot))
    xmax = asm_tot / MHZ
    ax.set_xlim(0, xmax * 1.3)
    for y, _, tot in bars:
        ax.text(tot / MHZ + 0.02 * xmax * 1.3, y, '%.1f s' % (tot / MHZ), va='center', ha='left',
                fontsize=7, color=INK)
    ax.set_yticks([1, 0], ['asm', 'RSA acc.'] if s == SIZES[0] else ['', ''])
    ax.tick_params(axis='y', length=0)
    ax.set_title('CTIDH-%d' % s, loc='left', color=INK)
    ax.set_xlabel('seconds')
    grid(ax, 'x')
    ax.spines['left'].set_visible(False)
fig.legend(handles=[plt.Rectangle((0, 0), 1, 1, color=c) for _, c in parts],
           labels=[n for n, _ in parts], loc='lower center', ncol=4, frameon=False,
           bbox_to_anchor=(0.5, 1.0), handlelength=1.2, columnspacing=1.2)
fig.savefig(out / 'c3split.pdf')
plt.close(fig)
print('figures written to', out)
