#!/usr/bin/env python3
# OpenSpades PS2 port. GPL-3.0-or-later, see ../../LICENSE.
"""Writes the VU1 program that draws the blocks of the map.

A batch is up to `MaxFaces` block faces with the same direction, from the same
part of the map. The program turns each into two flat triangles and hands them to
the GS. `src/vu_layout.h` says where everything is in the VU's memory, and
`Ps2Gfx::Scene` puts it there.

VU1 does two things per cycle (an "upper" and a "lower" instruction), and results
arrive 4 to 18 cycles later. So the inner loops are written down here in a readable
order, and `pipeline` interleaves up to a few faces at a time to fill the gaps
(modulo scheduling). The result is a new face about every 30 cycles.
"""

import argparse
import re

# has to match src/vu_layout.h
LAYOUT = dict(Matrix=0, Fog=4, Eye=5, Misc=6, Tag=7, ClipA=8, ClipB=9, ClipC=10,
              Table=40, Waves=200, OutTag=20, Header=276, Input=277, MaxAtOnce=5)

UPPER = {'itof0', 'ftoi0', 'ftoi4', 'add', 'sub', 'mul', 'mulq', 'mulaw', 'mula', 'adda', 'maddaz',
         'maddax', 'madday', 'maddy', 'maddaw', 'msubw', 'mulx', 'mulz', 'mulw', 'miniy', 'clipw'}


class Op:
    """One instruction: `text`, with the registers it writes and reads."""

    def __init__(self, text, pointer=None):
        self.text = text
        name, rest = (text.split(None, 1) + [''])[:2]
        self.name = name.split('.')[0]
        self.upper = self.name in UPPER
        self.pointer = pointer  # (register, step per turn) for memory operands
        parts = [p.strip() for p in rest.split(',')]
        reg = lambda s: re.findall(r'\b(vf\d\d|vi\d\d|ACC|Q|P)', s)
        writes, reads = reg(parts[0]) if parts else [], [r for p in parts[1:] for r in reg(p)]
        if self.name in ('sq', 'clipw'):
            reads += writes
            writes = ['CLIP'] if self.name == 'clipw' else []
        if self.name.startswith('madd') or self.name.startswith('msub'):
            reads.append('ACC')
        if self.name == 'fcand':
            reads.append('CLIP')
        # a write of some fields keeps the others
        self.writes = writes
        self.reads = [r for r in reads if r not in ('vf00', 'vi00')]
        self.latency = {'div': 7, 'eleng': 18, 'iadd': 1, 'iaddiu': 1, 'mtir': 1,
                        'fcand': 1}.get(self.name, 4)
        if 'ACC' in writes:
            self.latency = 1


def dependencies(ops, cyclic, ignore=()):
    """(from, to, cycles, turns): `to` has to come so much later than `from`."""
    edges = []
    n = len(ops)
    turns = 2 if cyclic else 1
    for r in {r for op in ops for r in op.writes + op.reads} - set(ignore):
        last_write, reads = None, []
        for i in range(n * turns):
            op, turn = ops[i % n], i // n
            if r in op.reads:
                if last_write is not None:
                    w, t = last_write
                    edges.append((w, i % n, ops[w].latency, turn - t))
                reads.append((i % n, turn))
            if r in op.writes:
                for u, t in reads:
                    if u != i % n or t != turn:
                        # Q and P are only replaced when the new value is ready
                        edges.append((u, i % n, 0 if r in 'QP' else 1, turn - t))
                if last_write is not None:
                    w, t = last_write
                    edges.append((w, i % n, ops[w].latency if r in 'QP' else 1, turn - t))
                last_write, reads = (i % n, turn), []
    return [e for e in edges if e[3] <= 1 and (cyclic or e[3] == 0)]


def modulo_schedule(ops, edges, interval, free_lower):
    """Rau's iterative modulo scheduling. Returns the cycle of each op, or None."""
    n = len(ops)
    height = [0] * n
    for _ in range(n):
        for a, b, lat, turn in edges:
            height[a] = max(height[a], height[b] + lat - interval * turn)
    if any(h > 2000 for h in height):
        return None
    time, before, table = [None] * n, [None] * n, {}
    waiting = set(range(n))
    budget = n * 60
    while waiting and budget:
        budget -= 1
        i = max(waiting, key=lambda k: (height[k], -k))
        waiting.discard(i)
        earliest = 0
        for a, b, lat, turn in edges:
            if b == i and time[a] is not None:
                earliest = max(earliest, time[a] + lat - interval * turn)
        unit = ops[i].upper
        slot = None
        for t in range(earliest, earliest + interval):
            s = t % interval
            if (unit, s) not in table and (unit or s in free_lower):
                slot = t
                break
        if slot is None:
            slot = earliest if before[i] is None else max(earliest, before[i] + 1)
            while not (unit or slot % interval in free_lower):
                slot += 1
        old = table.get((unit, slot % interval))
        if old is not None:
            time[old] = None
            waiting.add(old)
        table[(unit, slot % interval)] = i
        time[i] = before[i] = slot
        for a, b, lat, turn in edges:
            if a == i and b != i and time[b] is not None and time[b] < slot + lat - interval * turn:
                table.pop((ops[b].upper, time[b] % interval), None)
                time[b] = None
                waiting.add(b)
            if b == i and a != i and time[a] is not None and slot < time[a] + lat - interval * turn:
                table.pop((ops[a].upper, time[a] % interval), None)
                time[a] = None
                waiting.add(a)
    if waiting:
        return None
    first = min(time)
    shift = first // interval * interval
    time = [t - shift for t in time]
    for a, b, lat, turn in edges:
        assert time[b] + interval * turn >= time[a] + lat, (ops[a].text, ops[b].text)
    return time


def moved(op, amount):
    """The text of a memory instruction with its offset changed."""
    return re.sub(r'(-?\d+)\((vi\d\d)\)', lambda m: '%d(%s)' % (int(m[1]) + amount, m[2]), op.text)


class Program:
    def __init__(self):
        self.lines = []  # (upper, lower)
        self.labels = {}

    def label(self, name):
        self.labels[name] = len(self.lines)

    def add(self, *instructions):
        """Straight code, one instruction after the other. The VU waits for results."""
        for text in instructions:
            if text == 'end':
                self.lines.append(('nop[e]', 'nop'))
                self.lines.append(('nop', 'nop'))
            elif Op(text).upper:
                self.lines.append((text, 'nop'))
            else:
                self.lines.append(('nop', text))

    def block(self, texts):
        """Straight code, with whatever can go in parallel."""
        ops = [Op(t) for t in texts]
        edges = dependencies(ops, False)
        length = 400
        time = modulo_schedule(ops, edges, length, set(range(length)))
        rows = [['nop', 'nop'] for _ in range(max(time) + 1)]
        for op, t in zip(ops, time):
            rows[t][0 if op.upper else 1] = op.text
        self.lines += [tuple(r) for r in rows]

    def pipeline(self, name, texts, pointers, counter, end):
        """
        A loop. `pointers` are registers and how much they grow each turn; the loop
        ends when `counter` reaches `end`. Returns the number of extra turns.
        """
        ops = [Op(t) for t in texts]
        edges = dependencies(ops, True, set(pointers))
        smallest = max(sum(op.upper for op in ops), 4 * 7)
        best = None
        for interval in range(smallest, smallest + 12):
            # the pointers grow late in the loop, and then it jumps back
            grow = {}
            position = interval - 4
            for p in reversed(list(pointers)):
                grow[position] = p
                position -= 1
            free = set(range(interval)) - set(grow) - {interval - 2}
            time = modulo_schedule(ops, edges, interval, free)
            if not time:
                continue
            # What a batch costs. Turns before the first and after the last face write
            # nonsense to the space around the output, and there is not much of that.
            stages = max(time) // interval + 1
            cost = interval * (24 + stages)
            if stages <= LAYOUT['MaxAtOnce'] and (best is None or cost < best[0]):
                best = cost, interval, stages, time, grow
        cost, interval, stages, time, grow = best
        rows = [['nop', 'nop'] for _ in range(interval)]
        for op, t in zip(ops, time):
            stage, slot = divmod(t, interval)
            text = op.text
            for p, step in pointers.items():
                if '(%s)' % p in text:
                    grown = [s for s, q in grow.items() if q == p][0]
                    text = moved(op, -step * (stage + (slot > grown)))
            rows[slot][0 if op.upper else 1] = text
        for slot, p in grow.items():
            rows[slot][1] = 'iaddiu %s, %s, %d' % (p, p, pointers[p])
        rows[interval - 2][1] = 'ibne %s, %s, %s' % (counter, end, name)
        self.label(name)
        self.lines += [tuple(r) for r in rows]
        print('%s: %d cycles per face, %d at a time' % (name, interval, stages))
        return stages - 1


# --- registers ---------------------------------------------------------------------
# vf01-04 matrix, 05-08 corner offsets, 09 centre offset, 10 fog, 11 misc
# misc: x = table steps per block, y = last step, z = 0.5
# vi02 start of the buffer, 03 input, 04 output, 05 end, 06 count

def start(p, L):
    """What every batch begins with."""
    p.block(
        ['xtop vi02'] +
        ['lq.xyzw vf%02d, %d(vi00)' % (1 + i, L['Matrix'] + i) for i in range(4)] + [
            'lq.xyzw vf10, %d(vi00)' % L['Fog'],
            'lq.xyzw vf12, %d(vi00)' % L['Eye'],
            'lq.xyzw vf11, %d(vi00)' % L['Misc'],
            'lq.xyzw vf13, %d(vi02)' % L['Header'],
            'ilw.z vi06, %d(vi02)z' % L['Header'],
            'ilw.w vi07, %d(vi02)w' % L['Header'],
            'lq.xyzw vf05, 0(vi07)',
            'lq.xyzw vf06, 1(vi07)',
            'lq.xyzw vf07, 2(vi07)',
            'lq.xyzw vf08, 3(vi07)',
            'add.xy vf09, vf05, vf08',
            'mulz.xy vf09, vf09, vf11z',
            'add.xy vf09, vf09, vf13',
            'sub.xy vf09, vf09, vf12',
            'add.xy vf05, vf05, vf13',
            'add.xy vf06, vf06, vf13',
            'add.xy vf07, vf07, vf13',
            'add.xy vf08, vf08, vf13',
            'sub.xyzw vf14, vf14, vf14',
            'iaddiu vi03, vi02, %d' % L['Input'],
            'iaddiu vi04, vi02, %d' % (L['OutTag'] + 1),
        ])


def finish(p, L):
    """Sends what is behind the tag. vi08 is its first word."""
    p.add('lq.xyzw vf13, %d(vi00)' % L['Tag'],
          'sq.xyzw vf13, %d(vi02)' % L['OutTag'],
          'isw.x vi08, %d(vi02)x' % L['OutTag'],
          'iaddiu vi02, vi02, %d' % L['OutTag'],
          'xgkick vi02',
          'end')


def read_face():
    """vf15 = position, vf17 = colour, vf14 = distance to the eye"""
    return ['lq.xyzw vf15, 0(vi03)', 'lq.xyzw vf17, 1(vi03)', 'itof0.xyzw vf16, vf15',
            'itof0.xyzw vf18, vf17', 'add.xy vf14, vf16, vf09']


def shade_face(L):
    """Fog, by the distance: mixes the colour with that of the fog."""
    return ['eleng P, vf14', 'mfp.x vf19, P', 'mulx.x vf19, vf19, vf11x',
            'miniy.x vf19, vf19, vf11y', 'ftoi0.x vf19, vf19', 'mtir vi09, vf19x',
            # waves on water move this a little
            'ilw.w vi10, 0(vi03)w', 'ilw.x vi11, %d(vi10)x' % L['Waves'],
            'iadd vi09, vi09, vi11', 'lq.xyzw vf20, %d(vi09)' % L['Table'],
            'sub.xyzw vf18, vf18, vf10', 'mul.xyzw vf18, vf18, vf20',
            'add.xyzw vf18, vf18, vf10', 'ftoi0.xyzw vf18, vf18', 'sq.xyzw vf18, 0(vi04)']


def transform(out, zx, y, first=True):
    """
    A corner to the picture, times its depth. Always in the order w, z, x, y: faces
    that share a corner have to get exactly the same result, or there are cracks.
    """
    ops = ['mulaw.xyzw ACC, vf04, vf00w', 'maddaz.xyzw ACC, vf03, %sz' % zx,
           'maddax.xyzw ACC, vf01, %sx' % zx] if first else []
    return ops + ['maddy.xyzw %s, vf02, %sy' % (out, y)]


def project(reg, slot):
    """
    To pixels, and to the output. The GS draws a triangle for every corner after the
    first two. Those have a bit in w that says so, which `Ps2Gfx::SendProgram` has put
    there once and for all.
    """
    fields = 'xyz' if slot <= 2 else 'xyzw'
    return ['div Q, vf00w, %sw' % reg, 'mulq.xyzw %s, %s, Q' % (reg, reg),
            'ftoi4.xyzw %s, %s' % (reg, reg), 'sq.%s %s, %d(vi04)' % (fields, reg, slot)]


def fast(p, L, name, texts):
    p.label(name)
    start(p, L)
    # The number of turns is only known after scheduling, but it does not change the
    # length of this part.
    at = len(p.lines)
    p.lines += [None] * 8
    extra = p.pipeline(name + 'Loop', texts, {'vi03': 2, 'vi04': 5}, 'vi04', 'vi05')
    after, p.lines = p.lines[at + 8:], p.lines[:at]
    p.add('iaddiu vi07, vi06, %d' % extra, 'iadd vi05, vi07, vi07', 'iadd vi05, vi05, vi05',
          'iadd vi05, vi05, vi07', 'iadd vi05, vi05, vi04',
          'iaddiu vi08, vi06, 0x7fff', 'iaddiu vi08, vi08, 1', 'nop')
    p.lines += after
    finish(p, L)


def make(L):
    p = Program()

    # Faces with corners at two different y: two pairs of corners that only differ in
    # their last step.
    body = read_face() + ['add.xyz vf21, vf16, vf05', 'add.xyz vf22, vf16, vf08']
    body += transform('vf23', 'vf21', 'vf21') + transform('vf24', 'vf21', 'vf22', False)
    body += transform('vf25', 'vf22', 'vf21') + transform('vf26', 'vf22', 'vf22', False)
    for i in range(4):
        body += project('vf%d' % (23 + i), i + 1)
    fast(p, L, 'Wide', body + shade_face(L))

    # faces that look along y
    body = read_face() + ['add.xyz vf21, vf16, vf05', 'add.xyz vf22, vf16, vf08']
    for i, (z, x) in enumerate([('vf21', 'vf21'), ('vf21', 'vf22'), ('vf22', 'vf21'),
                                ('vf22', 'vf22')]):
        out = 'vf%d' % (23 + i)
        body += ['mulaw.xyzw ACC, vf04, vf00w', 'maddaz.xyzw ACC, vf03, %sz' % z,
                 'maddax.xyzw ACC, vf01, %sx' % x, 'maddy.xyzw %s, vf02, vf21y' % out]
    for i in range(4):
        body += project('vf%d' % (23 + i), i + 1)
    fast(p, L, 'Along', body + shade_face(L))

    # The same for all directions, and leaves out faces that the GS cannot draw as they
    # are: those that reach behind the eye or too far beside the picture.
    p.label('Near')
    start(p, L)
    p.add('lq.xyzw vf28, %d(vi00)' % L['ClipA'], 'lq.xyzw vf29, %d(vi00)' % L['ClipB'],
          'lq.xyzw vf30, %d(vi00)' % L['ClipC'],
          'iadd vi05, vi06, vi06', 'iadd vi05, vi05, vi03', 'iaddiu vi08, vi00, 0x7fff',
          'iaddiu vi08, vi08, 1')
    p.label('NearLoop')
    body = read_face()
    for i in range(4):
        r = 'vf%d' % (23 + i)
        body += ['add.xyz vf21, vf16, vf%02d' % (5 + i)] + transform(r, 'vf21', 'vf21')
        body += ['mul.xyzw vf22, %s, vf28' % r, 'mulaw.xyzw ACC, vf22, vf00w',
                 'maddaw.xyzw ACC, vf30, vf00w', 'msubw.xyzw vf22, vf29, %sw' % r,
                 'mulw.w vf27, vf29, %sw' % r, 'clipw.xyz vf22, vf27w']
    for i in range(4):
        body += project('vf%d' % (23 + i), i + 1)
    p.block(body + shade_face(L) + ['fcand vi01, 0xffffff'])
    p.add('iaddiu vi03, vi03, 2', 'nop', 'nop', 'ibne vi01, vi00, NearSkip', 'nop',
          'iaddiu vi04, vi04, 5', 'iaddiu vi08, vi08, 1')
    p.label('NearSkip')
    p.add('nop', 'nop', 'ibne vi03, vi05, NearLoop', 'nop')
    finish(p, L)
    return p


def check_layout(path):
    """The two descriptions of the VU's memory have to be the same."""
    text = open(path).read()
    for name, value in LAYOUT.items():
        found = re.search(r'\b%s = (\d+)' % name, text)
        assert found and int(found[1]) == value, name


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--layout', required=True)
    parser.add_argument('--program', required=True)
    parser.add_argument('--header', required=True)
    args = parser.parse_args()
    check_layout(args.layout)
    p = make(LAYOUT)

    with open(args.program, 'w') as f:
        f.write('; Made by tools/make_vu_program.py\n.vu\n.align 4\n.global vu_program\n'
                '.global vu_program_end\nvu_program:\n')
        for i, (upper, lower) in enumerate(p.lines):
            for name, at in p.labels.items():
                if at == i:
                    f.write('%s:\n' % name)
            f.write('\t%-36s %s\n' % (upper, lower))
        f.write('.align 4\nvu_program_end:\n')
    with open(args.header, 'w') as f:
        f.write('// Made by tools/make_vu_program.py\n#pragma once\n\nnamespace ps2 {\n'
                '\t/** Where the parts of the VU1 program start, in instructions. */\n'
                '\tenum VuEntry {\n')
        for name in ('Wide', 'Along', 'Near'):
            f.write('\t\tVu%s = %d,\n' % (name, p.labels[name]))
        f.write('\t};\n} // namespace ps2\n')


main()
