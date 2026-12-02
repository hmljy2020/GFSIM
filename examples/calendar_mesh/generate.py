#!/usr/bin/env python3
"""Expand a fixed Calendar mesh into standalone GFIR v0; no simulator imports."""
from pathlib import Path
import argparse

NODES = range(9)
DEPTH = 4
CALENDAR = {
    0: (None, (1, 2)), 1: (0, (5, 6)), 2: (1, (7, 8)),
    4: (1, (8, 9)), 7: (None, (12,)), 6: (7, (14,)),
    8: (7, (14,)), 3: (6, (16,)), 5: (8, (16,)),
}


def neighbors(n):
    return [p for p in NODES if abs(n // 3 - p // 3) + abs(n % 3 - p % 3) == 1]


EDGES = [(a, b) for a in NODES for b in neighbors(a)]


class IR:
    def __init__(self):
        self.lines = []
        self.serial = 0
        self.indent = 0

    def line(self, s):
        self.lines.append('  ' * self.indent + s)

    def begin(self, s):
        self.line(s + ' {')
        self.indent += 1

    def end(self):
        self.indent -= 1
        self.line('}')

    def value(self, s):
        self.serial += 1
        v = f'%v{self.serial}'
        self.line(f'{v} = {s}')
        return v

    def c(self, n, typ='i32'):
        if typ == 'i1':
            n = 'true' if n else 'false'
            return self.value(f'arith.constant {n}')
        return self.value(f'arith.constant {n} : {typ}')

    def op(self, op, a, b, typ='i32'):
        return self.value(f'arith.{op} {a}, {b} : {typ}')

    def cmp(self, op, a, b):
        return self.value(f'arith.cmpi {op}, {a}, {b} : i32')

    def has(self, v, mask):
        return self.cmp('ne', self.op('andi', v, self.c(mask)), self.c(0))

    def call(self, receiver, method, args=(), result=None, kind=None):
        # Arguments are (SSA name, scalar type) pairs.
        params = ', '.join(a for a, _ in args)
        sig = ', '.join(t for _, t in args)
        ty = f'{kind}, ' if kind else ''
        expr = f'gfir.call {receiver}::@{method}({params}) : {ty}({sig}) -> {result or "()"}'
        if result:
            return self.value(expr)
        self.line(expr)

    def read(self, state):
        return self.call('@' + state, 'read', result='i32')

    def write(self, state, value):
        self.call('@' + state, 'write', [(value, 'i32')])

    def queue(self, edge, direction, method, value=None, result=None):
        return self.call(f'%{direction}_{edge[0]}_{edge[1]}', method,
                         [] if value is None else [(value, 'i32')], result,
                         f'!gfir.queue<i32, {direction}>')

    def router(self, n, method, args=(), result='i32'):
        return self.call(f'%routers[{self.c(n)} : i32]', method, args, result,
                         '!gfir.array<9 x !gfir.module_ref<@Router, const>>')

    def choose(self, cond, yes, no, typ='i32'):
        v = self.value(f'scf.if {cond} -> ({typ}) {{')
        self.indent += 1
        self.line(f'scf.yield {yes} : {typ}')
        self.indent -= 1
        self.line('} else {')
        self.indent += 1
        self.line(f'scf.yield {no} : {typ}')
        self.end()
        return v

    def due(self, n, tick):
        tests = [self.cmp('eq', tick, self.c(t)) for t in CALENDAR[n][1]]
        result = tests[0]
        for test in tests[1:]:
            result = self.op('ori', result, test, 'i1')
        return result


def router(ir):
    # One stateless algorithm definition, instantiated once per logical node.
    # Queues belong to the network execution engine; parameters are plain values.
    ir.begin('gfir.module @Router()')
    ir.begin('gfir.method @Evaluate(%header: i32, %available: i1, %ownPath: i32, %targets: i32, %blocked: i32) -> i32 attributes {const}')
    zero = ir.c(0)
    tag = ir.op('andi', '%header', ir.c(7 << 18))
    tag_ok = ir.cmp('eq', tag, ir.c(1 << 18))
    own = ir.cmp('ne', ir.op('andi', '%header', '%ownPath'), zero)
    room = ir.cmp('eq', ir.op('andi', '%targets', '%blocked'), zero)
    ready = ir.op('andi', '%available', tag_ok, 'i1')
    ready = ir.op('andi', ready, own, 'i1')
    ready = ir.op('andi', ready, room, 'i1')
    plan = ir.choose(ready, ir.op('ori', '%header', ir.c(1 << 30)), ir.c(1 << 31))
    ir.line(f'gfir.return {plan} : i32')
    ir.end()
    ir.end()


def evaluate(ir, n, tick, zero):
    ingress, _ = CALENDAR[n]
    due = ir.due(n, tick)
    plan = ir.value(f'scf.if {due} -> (i32) {{')
    ir.indent += 1
    if ingress is None:
        header, available = f'%h{n}', ir.has('%offers', 1 << n)
    else:
        empty = ir.queue((ingress, n), 'in', 'empty', result='i1')
        available = ir.op('xori', empty, ir.c(True, 'i1'), 'i1')
        header = ir.value(f'scf.if {available} -> (i32) {{')
        ir.indent += 1
        h = ir.queue((ingress, n), 'in', 'peek', result='i32')
        ir.line(f'scf.yield {h} : i32')
        ir.indent -= 1
        ir.line('} else {')
        ir.indent += 1
        ir.line(f'scf.yield {zero} : i32')
        ir.end()
    peers = [p for p in neighbors(n) if p != ingress]
    targets = ir.op('andi', header, ir.c(sum(1 << (2*p+1) for p in peers)))
    blocked = zero
    for p in peers:
        full = ir.queue((n, p), 'out', 'full', result='i1')
        blocked = ir.op('ori', blocked, ir.choose(full, ir.c(1 << (2*p+1)), zero))
    args = [(header, 'i32'), (available, 'i1'), (ir.c(1 << (2*n+1)), 'i32'),
            (targets, 'i32'), (blocked, 'i32')]
    result = ir.router(n, 'Evaluate', args)
    ir.line(f'scf.yield {result} : i32')
    ir.indent -= 1
    ir.line('} else {')
    ir.indent += 1
    ir.line(f'scf.yield {zero} : i32')
    ir.end()
    return plan


def commit(ir, n, plan, zero):
    ingress, _ = CALENDAR[n]
    active = ir.has(plan, 1 << 30)
    events = ir.value(f'scf.if {active} -> (i32) {{')
    ir.indent += 1
    header = ir.op('andi', plan, ir.c((1 << 21) - 1))
    mask = zero
    for p in neighbors(n):
        if p == ingress:
            continue
        target = ir.has(header, 1 << (2*p+1))
        ir.begin(f'scf.if {target}')
        ir.queue((n, p), 'out', 'write', value=header)
        ir.end()
        mask = ir.op('ori', mask, ir.choose(target, ir.c(1 << EDGES.index((n, p))), zero))
    if ingress is not None:
        ir.queue((ingress, n), 'in', 'pop')
    else:
        mask = ir.op('ori', mask, ir.c(1 << 25))
    mask = ir.op('ori', mask, ir.choose(ir.has(header, 1 << (2*n)), ir.c(1 << 24), zero))
    ir.line(f'scf.yield {mask} : i32')
    ir.indent -= 1
    ir.line('} else {')
    ir.indent += 1
    ir.line(f'scf.yield {zero} : i32')
    ir.end()
    return events


def controller(ir):
    ports = [f'{d} %{d}_{a}_{b}: i32' for a, b in EDGES for d in ('in', 'out')]
    ports.append('ref %routers: !gfir.array<9 x !gfir.module_ref<@Router, const>>')
    ir.begin(f'gfir.module @Calendar({", ".join(ports)})')
    fields = ('time', 'cycle', 'injected', 'sent', 'readable', 'delivered', 'faults')
    for field in fields:
        ir.line(f'gfir.state @{field} : i32 = 0')
    args = ', '.join(['%offers: i32'] + [f'%h{n}: i32' for n in NODES])
    ir.begin(f'gfir.method @Tick({args}) -> i32')
    tick = ir.read('time')
    zero = ir.c(0)
    plans, faults, readable = [], zero, zero
    for n in NODES:
        plan = evaluate(ir, n, tick, zero)
        plans.append(plan)
        fault = ir.has(plan, 1 << 31)
        faults = ir.op('ori', faults, ir.choose(fault, ir.c(1 << n), zero))
    # Read before any write/pop, including when a global reservation fails.
    for i, edge in enumerate(EDGES):
        empty = ir.queue(edge, 'in', 'empty', result='i1')
        readable = ir.op('ori', readable, ir.choose(empty, zero, ir.c(1 << i)))
    history = ir.read('faults')
    faults = ir.choose(ir.cmp('eq', history, zero), faults, history)
    healthy = ir.cmp('eq', faults, zero)
    ir.write('cycle', tick)
    ir.write('faults', faults)
    ir.write('readable', readable)
    for name in ('injected', 'sent', 'delivered'):
        ir.write(name, zero)
    ir.begin(f'scf.if {healthy}')
    sent, delivered, injected, active = zero, zero, zero, zero
    for n in NODES:
        result = commit(ir, n, plans[n], zero)
        active = ir.op('ori', active, plans[n])
        sent = ir.op('ori', sent, ir.op('andi', result, ir.c((1 << 24) - 1)))
        delivered = ir.op('ori', delivered, ir.choose(ir.has(result, 1 << 24), ir.c(1 << n), zero))
        injected = ir.op('ori', injected, ir.choose(ir.has(result, 1 << 25), ir.c(1 << n), zero))
    for name, value in [('sent', sent), ('delivered', delivered), ('injected', injected)]:
        ir.write(name, value)
    # One progress signal for a productive cycle; no debug stream per router.
    ir.begin(f'scf.if {ir.has(active, 1 << 30)}')
    ir.line('gfir.mark_progress')
    ir.end()
    advance = ir.cmp('ult', tick, ir.c(255))
    ir.begin(f'scf.if {advance}')
    ir.write('time', ir.op('addi', tick, ir.c(1)))
    ir.end()
    ir.end()
    ir.line(f'gfir.return {faults} : i32')
    ir.end()
    for field in fields:
        ir.begin(f'gfir.method @{field.capitalize()}() -> i32 attributes {{const}}')
        v = ir.read(field)
        ir.line(f'gfir.return {v} : i32')
        ir.end()
    ir.end()


def render(depth=DEPTH):
    ir = IR()
    ir.line('// Generated by generate.py. Standalone GFIR v0 input.')
    ir.line('// Flit: opcode [20:18], P_i at 2*i+1, L_i at 2*i.')
    ir.begin('module')
    router(ir)
    controller(ir)
    ir.begin('gfir.module @CalendarMesh()')
    for a, b in EDGES:
        delay = 3 if (a, b) == (1, 4) else 2
        ir.line(f'gfir.queue @link_{a}_{b} : i32 {{capacity = {depth}, latency = {delay}}}')
    ir.line('gfir.instance @routers[9] of @Router {}')
    bindings = [f'{d}_{a}_{b} = @link_{a}_{b}' for a, b in EDGES for d in ('in', 'out')]
    bindings.append('routers = @routers')
    ir.line('gfir.instance @calendar of @Calendar {' + ', '.join(bindings) + '}')
    ir.end()
    ir.end()
    return '\n'.join(ir.lines) + '\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('output', type=Path)
    parser.add_argument('--depth', type=int, default=DEPTH)
    args = parser.parse_args()
    args.output.write_text(render(args.depth))
