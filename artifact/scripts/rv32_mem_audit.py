#!/usr/bin/env python3
"""rv32_mem_audit.py OBJDUMP ELF SRCROOT [OUT.tsv]

Address audit of the CTIDH code in a linked RV32 image.  For every load and
store in a CTIDH function (source file under crypto_nike/ctidh/), it decides
whether the base register can hold a computed value, as opposed to

  sp     the stack pointer, plus constant offsets,
  glob   an address formed by lui/auipc (a global), plus constant offsets,
  arg    a pointer argument (a0-a7 on entry), plus constant offsets,
  ld     a pointer loaded from memory (whose own load is audited),

by a forward data-flow analysis over the function's control-flow graph.
The lattice value of a register is a set of these kinds; 'calc' marks a
value computed by any other operation (an index, a scaled offset, the sum
of two variable registers, or a call's return value).  An access is
flagged when its base may be 'calc', i.e. when its address may depend on
data other than a pointer and constant offsets.  A pointer advanced by a
constant step in a loop (addi) keeps its kind.

Output: one line per flagged source line, with its counts, function and
source text, for classification by hand; plus a summary per kind.  The
analysis is conservative (flow-sensitive but not path-sensitive): a flagged
access is not necessarily secret-indexed, but an unflagged one has an
address that is a pointer, the stack or a global plus constant offsets
along every path.
"""
import collections
import re
import subprocess
import sys

OBJDUMP, ELF, SRCROOT = sys.argv[1:4]
OUT = sys.argv[4] if len(sys.argv) > 4 else None

REGS = ['zero', 'ra', 'sp', 'gp', 'tp', 't0', 't1', 't2', 's0', 's1'] + \
       ['a%d' % i for i in range(8)] + ['s%d' % i for i in range(2, 12)] + ['t3', 't4', 't5', 't6']
ALIAS = {'fp': 's0'}
LOADS = {'lb', 'lh', 'lw', 'lbu', 'lhu', 'flw', 'c.lw', 'c.lwsp'}
STORES = {'sb', 'sh', 'sw', 'fsw'}
BRANCH = {'beq', 'bne', 'blt', 'bge', 'bltu', 'bgeu', 'beqz', 'bnez', 'bltz', 'bgez',
          'blez', 'bgtz', 'bgt', 'ble', 'bgtu', 'bleu'}
CALLER_SAVED = ['ra', 't0', 't1', 't2', 't3', 't4', 't5', 't6'] + ['a%d' % i for i in range(8)]
CONST = frozenset({'const'})
CALC = frozenset({'calc'})
LUI = frozenset({'lui'})
UPPER = LUI
BASES = frozenset({'sp', 'arg', 'glob', 'lui'})

ins_re = re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')
fn_re = re.compile(r'^([0-9a-f]+) <([^>]+)>:$')
loc_re = re.compile(r'^(/\S+):(\d+)')


def parse():
    """Functions of the image: name -> list of (addr, mnem, ops, loc)."""
    txt = subprocess.run([OBJDUMP, '-dl', '--no-show-raw-insn', ELF],
                         capture_output=True, text=True, check=True).stdout
    funcs, cur, loc = {}, None, None
    for line in txt.splitlines():
        m = fn_re.match(line)
        if m and not m[2].startswith('.L'):      # local labels continue the function
            cur = funcs.setdefault((m[1], m[2]), [])   # static functions can share a name
            loc = None
            continue
        m = loc_re.match(line)
        if m:
            loc = (m[1], int(m[2]))
            continue
        m = ins_re.match(line)
        if m and cur is not None:
            ops = m[3].split('#')[0].strip()
            cur.append((int(m[1], 16), m[2], ops, loc))
    return funcs


def reg(x):
    x = x.strip()
    return ALIAS.get(x, x)


def operands(ops):
    return [o.strip() for o in re.split(r',(?![^(]*\))', ops)] if ops else []


def transfer(state, mnem, ops):
    """Apply one instruction to the register state (dict reg -> frozenset)."""
    o = operands(ops)
    get = lambda r: CONST if reg(r) == 'zero' else state.get(reg(r), CALC)
    def setr(r, v):
        r = reg(r)
        if r != 'zero':
            state[r] = v
    m = mnem.replace('c.', '')
    if m in LOADS:
        setr(o[0], frozenset({'ld'}))
    elif m in STORES or m in BRANCH or m in ('j', 'ret', 'nop', 'fence', 'ebreak', 'ecall'):
        pass
    elif m in ('jal', 'call', 'jalr', 'tail') and not (m == 'jalr' and len(o) == 1 and reg(o[0]) == 'ra'
                                                       and False):
        for r in CALLER_SAVED:
            state[r] = CALC
    elif m in ('li',):
        setr(o[0], CONST)
    elif m == 'auipc':
        setr(o[0], frozenset({'glob'}))
    elif m == 'lui':
        setr(o[0], LUI)                  # a global's address or a large constant
    elif m == 'mv':
        setr(o[0], get(o[1]))
    elif m == 'addi':
        setr(o[0], get(o[1]))
    elif m in ('add', 'sub'):
        a, b = get(o[1]), get(o[2])
        if m == 'add' and a == CONST:
            setr(o[0], b)
        elif b == CONST:
            setr(o[0], a)
        elif m == 'add' and (a <= UPPER and b <= BASES or b <= UPPER and a <= BASES):
            # a base (stack, argument or global) plus a lui constant: a
            # global's address or a large frame offset, not an index
            setr(o[0], ((a | b) - UPPER) or frozenset({'glob'}))
        else:
            setr(o[0], CALC)
    elif o and re.match(r'^[a-z]', o[0]) and reg(o[0]) in REGS:
        # every other instruction that writes a register: a computed value,
        # unless all its register inputs are constants
        ins = [get(x) for x in o[1:] if reg(x) in REGS]
        setr(o[0], CONST if ins and all(v == CONST for v in ins) else CALC)


def join(a, b):
    out = dict(a)
    for r, v in b.items():
        out[r] = out.get(r, frozenset()) | v
    return out


def analyse(insns):
    addr = [i[0] for i in insns]
    index = {a: k for k, a in enumerate(addr)}
    succ = []
    for k, (a, mnem, ops, _) in enumerate(insns):
        m = mnem.replace('c.', '')
        o = operands(ops)
        nxt = [k + 1] if k + 1 < len(insns) else []
        if m in BRANCH or m == 'j' or (m == 'jal' and o and reg(o[0]) == 'zero'):
            t = int(o[-1].split()[0], 16) if o and re.match(r'^[0-9a-f]+', o[-1]) else None
            tk = [index[t]] if t in index else []
            succ.append(tk + ([] if m == 'j' or m == 'jal' else nxt))
        elif m == 'jr' and o and reg(o[0]) != 'ra':
            succ.append(list(range(len(insns))))   # indirect jump: any instruction
        elif m in ('ret', 'tail', 'jr'):
            succ.append([])
        else:
            succ.append(nxt)
    entry = {r: frozenset({'arg'}) for r in ['a%d' % i for i in range(8)]}
    entry['sp'] = frozenset({'sp'})
    entry['gp'] = frozenset({'glob'})
    entry['tp'] = frozenset({'glob'})
    for r in ['ra', 's0', 's1'] + ['s%d' % i for i in range(2, 12)] + ['t%d' % i for i in range(7)]:
        entry[r] = CALC
    instate = [None] * len(insns)
    instate[0] = entry
    work = [0]
    while work:
        k = work.pop()
        st = dict(instate[k])
        transfer(st, insns[k][1], insns[k][2])
        for s in succ[k]:
            new = st if instate[s] is None else join(instate[s], st)
            if new != instate[s]:
                instate[s] = new
                work.append(s)
    return instate


def main():
    funcs = parse()
    flagged = collections.Counter()
    where = {}
    totals = collections.Counter()
    for (_, name), insns in funcs.items():
        if not insns:
            continue
        locs = [i[3] for i in insns if i[3]]
        if not locs or '/crypto_nike/ctidh/' not in locs[0][0]:
            continue
        states = analyse(insns)
        for (a, mnem, ops, loc), st in zip(insns, states):
            m = mnem.replace('c.', '')
            if m not in LOADS and m not in STORES:
                continue
            if st is None:
                totals['unreachable'] += 1
                continue
            base = reg(re.search(r'\((\w+)\)', ops)[1])
            kinds = CONST if base == 'zero' else st.get(base, CALC)
            kinds = frozenset('glob' if k == 'lui' else k for k in kinds)
            if 'calc' in kinds:
                totals['flagged'] += 1
                f = loc[0].split('/crypto_nike/ctidh/')[-1] if loc else '?'
                key = (f, loc[1] if loc else 0)
                flagged[key] += 1
                where.setdefault(key, set()).add(re.sub(r'^highctidh_\d+_', '', name))
            else:
                totals['/'.join(sorted(kinds))] += 1
    lines = []
    for (f, ln), n in sorted(flagged.items()):
        try:
            text = open(f'{SRCROOT}/crypto_nike/ctidh/{f}').read().splitlines()[ln - 1].strip()
        except (OSError, IndexError):
            text = '?'
        lines.append(f'{f}:{ln}\t{n}\t{",".join(sorted(where[(f, ln)]))}\t{text}')
    if OUT:
        open(OUT, 'w').write('\n'.join(lines) + '\n')
    else:
        print('\n'.join(lines))
    acc = sum(v for k, v in totals.items() if k != 'unreachable')
    print(f'# accesses {acc}; flagged {totals["flagged"]} on {len(flagged)} source lines; '
          + '; '.join(f'{k} {v}' for k, v in sorted(totals.items()) if k != 'flagged'),
          file=sys.stderr)


main()
