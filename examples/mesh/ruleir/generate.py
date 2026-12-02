#!/usr/bin/env python3
"""Static 8x5 XY mesh: three router shapes, one independent rule per output."""
from pathlib import Path
import argparse

COLUMNS, ROWS = 8, 5
NODES = COLUMNS * ROWS
# Direction numbering matches the ordinary MeshNode round-robin order.
def ports(node):
    x, y = node % COLUMNS, node // COLUMNS
    return [(1, None)] + ([(2, node-1)] if x else []) + ([(3, node+1)] if x+1 < COLUMNS else []) + ([(4, node-COLUMNS)] if y else []) + ([(5, node+COLUMNS)] if y+1 < ROWS else [])

class IR:
    def __init__(self): self.lines, self.serial, self.indent = [], 0, 0
    def line(self, text): self.lines.append('  '*self.indent + text)
    def begin(self, text): self.line(text+' {'); self.indent += 1
    def end(self): self.indent -= 1; self.line('}')
    def val(self, expr):
        self.serial += 1
        name = f'%v{self.serial}'
        self.line(f'{name} = {expr}')
        return name
    def c(self, x, t='i32'): return self.val(f'arith.constant {x} : {t}')
    def op(self, op, a, b, t='i32'): return self.val(f'arith.{op} {a}, {b} : {t}')
    def cmp(self, op, a, b, t='i32'): return self.val(f'arith.cmpi {op}, {a}, {b} : {t}')
    def call(self, receiver, name, args=(), result=None, receiver_type=None):
        a = ', '.join(x for x, _ in args)
        t = ', '.join(t for _, t in args)
        prefix = f'{receiver_type}, ' if receiver_type else ''
        expr = f'gfir.call {receiver}::@{name}({a}) : {prefix}({t}) -> {result or "()"}'
        return self.val(expr) if result else self.line(expr)
    def read(self, name, t='i32'): return self.call('@'+name, 'read', result=t)
    def choose(self, condition, yes, no, t='i32'):
        v = self.val(f'scf.if {condition} -> ({t}) {{'); self.indent += 1
        self.line(f'scf.yield {yes} : {t}'); self.indent -= 1
        self.line('} else {'); self.indent += 1
        self.line(f'scf.yield {no} : {t}'); self.end()
        return v
    def q(self, i, direction, method, args=(), result=None):
        return self.call(f'%{direction}{i}', method, args, result, f'!gfir.queue<i64, {direction}>')


def selected(ir, n, index, consume=False, i=0):
    """Mutually exclusive input selection; guard only touches the chosen input."""
    if i == n-1:
        return ir.q(i, 'in', 'pop' if consume else 'peek', result=None if consume else 'i64')
    condition = ir.cmp('eq', index, ir.c(i))
    value = None
    if consume: ir.begin(f'scf.if {condition}')
    else:
        value = ir.val(f'scf.if {condition} -> (i64) {{'); ir.indent += 1
    item = ir.q(i, 'in', 'pop' if consume else 'peek', result=None if consume else 'i64')
    if not consume: ir.line(f'scf.yield {item} : i64')
    ir.indent -= 1; ir.line('} else {'); ir.indent += 1
    item = selected(ir, n, index, consume, i+1)
    if not consume: ir.line(f'scf.yield {item} : i64')
    ir.end()
    return value


def router(ir, n):
    ps = ', '.join(f'{d} %{d}{i}: i64' for i in range(n) for d in ('in', 'out'))
    ir.begin(f'gfir.module @Router{n}({ps})')
    ir.line('gfir.param @x : i64 = 0')
    ir.line('gfir.param @y : i64 = 0')
    for o in range(n):
        ir.line(f'gfir.param @direction{o} : i32 = 1')
        ir.line(f'gfir.state @next{o} : i32 = 0')
    ir.begin('gfir.method @Route(%packet: i64) -> i32 attributes {const}')
    x, y = ir.read('x', 'i64'), ir.read('y', 'i64')
    dx = ir.op('andi', '%packet', ir.c(7 << 17, 'i64'), 'i64')
    dy = ir.op('andi', '%packet', ir.c(7 << 20, 'i64'), 'i64')
    result = ir.c(1)
    for cmp, a, b, direction in [('ult', y, dy, 5), ('ugt', y, dy, 4), ('ugt', x, dx, 2), ('ult', x, dx, 3)]:
        result = ir.choose(ir.cmp(cmp, a, b, 'i64'), ir.c(direction), result)
    ir.line(f'gfir.return {result} : i32'); ir.end()
    for i in range(n):
        ir.begin(f'gfir.method @Request{i}() -> i32 attributes {{const}}')
        empty = ir.q(i, 'in', 'empty', result='i1')
        value = ir.val(f'scf.if {empty} -> (i32) {{'); ir.indent += 1
        none = ir.c(0); ir.line(f'scf.yield {none} : i32')
        ir.indent -= 1; ir.line('} else {'); ir.indent += 1
        packet = ir.q(i, 'in', 'peek', result='i64')
        route = ir.call('@self', 'Route', [(packet, 'i64')], 'i32')
        ir.line(f'scf.yield {route} : i32'); ir.end()
        ir.line(f'gfir.return {value} : i32'); ir.end()
    req_sig = ', '.join(f'%r{i}: i32' for i in range(n))
    req_args = [(f'%r{i}', 'i32') for i in range(n)]
    ir.begin(f'ruleir.method @Grant(%direction: i32, %cursor: i32, {req_sig}) -> i32 attributes {{const}}')
    winner = ir.c(n)
    matches = [ir.cmp('eq', f'%r{i}', '%direction') for i in range(n)]
    for i in reversed(range(n)): winner = ir.choose(matches[i], ir.c(i), winner)
    for i in reversed(range(n)):
        eligible = ir.op('andi', matches[i], ir.cmp('uge', ir.c(i), '%cursor'), 'i1')
        winner = ir.choose(eligible, ir.c(i), winner)
    ir.line(f'gfir.return {winner} : i32'); ir.end()
    ir.begin('ruleir.method @Read(%winner: i32) -> i64 attributes {const}')
    packet = selected(ir, n, '%winner')
    ir.line(f'gfir.return {packet} : i64'); ir.end()
    ir.begin('ruleir.method @Consume(%winner: i32)')
    selected(ir, n, '%winner', True)
    ir.line('gfir.return'); ir.end()
    for o in range(n):
        ir.begin(f'ruleir.method @Forward{o}(%winner: i32)')
        packet = ir.call('@self', 'Read', [('%winner', 'i32')], 'i64')
        if o: packet = ir.op('addi', packet, ir.c(1 << 23, 'i64'), 'i64')
        ir.q(o, 'out', 'write', [(packet, 'i64')])
        ir.call('@self', 'Consume', [('%winner', 'i32')])
        ir.line('gfir.return'); ir.end()
        ir.begin(f'ruleir.rule @Send{o}({req_sig})')
        def grant():
            return ir.call('@self', 'Grant', [(ir.read(f'direction{o}'), 'i32'), (ir.read(f'next{o}'), 'i32')] + req_args, 'i32')
        ir.begin('ruleir.guard')
        winner = grant(); valid = ir.cmp('ult', winner, ir.c(n))
        ir.line(f'gfir.return {valid} : i1'); ir.end()
        winner = grant()
        ir.call('@self', f'Forward{o}', [(winner, 'i32')])
        next_cursor = ir.op('addi', winner, ir.c(1))
        next_cursor = ir.choose(ir.cmp('eq', next_cursor, ir.c(n)), ir.c(0), next_cursor)
        ir.call(f'@next{o}', 'write', [(next_cursor, 'i32')])
        ir.line('gfir.mark_progress')
        ir.line('gfir.return'); ir.end()
    ir.begin('gfir.work')
    requests = [(ir.call('@self', f'Request{i}', result='i32'), 'i32') for i in range(n)]
    for o in range(n): ir.call('@self', f'Send{o}', requests, 'i1')
    ir.end(); ir.end()


def render():
    ir = IR(); ir.line('// Generated by generate.py; payload: id[10:0], src[16:11], dst[22:17], hops[26:23].')
    ir.begin('module')
    for n in (3, 4, 5): router(ir, n)
    ir.begin('gfir.module @Traffic(out %inject: !gfir.array<40 x i64>, in %deliver: !gfir.array<40 x i64>)')
    for name, port, direction, method, result, write in [('Full', 'inject', 'out', 'full', 'i1', False), ('Inject', 'inject', 'out', 'write', None, True), ('Empty', 'deliver', 'in', 'empty', 'i1', False), ('Peek', 'deliver', 'in', 'peek', 'i64', False), ('Pop', 'deliver', 'in', 'pop', None, False)]:
        args = '%node: i32' + (', %packet: i64' if write else '')
        ir.begin(f'gfir.method @{name}({args})' + (f' -> {result}' if result else '') + (' attributes {const}' if result else ''))
        v = ir.call(f'%{port}[%node : i32]', method, [('%packet', 'i64')] if write else [], result, f'!gfir.array<40 x !gfir.queue<i64, {direction}>>')
        ir.line(f'gfir.return {v} : {result}' if result else 'gfir.return'); ir.end()
    ir.end()
    ir.begin('gfir.module @RuleMesh()')
    ir.line('gfir.queue @inject[40] : i64 {capacity = 2, latency = 1}')
    ir.line('gfir.queue @deliver[40] : i64 {capacity = 2, latency = 1}')
    for node in range(NODES):
        for _, peer in ports(node)[1:]:
            ir.line(f'gfir.queue @link_{node}_to_{peer} : i64 {{capacity = 2, latency = 1}}')
    for node in range(NODES):
        p = ports(node); bindings = []
        for i, (_, peer) in enumerate(p):
            bindings += [f'in{i} = @inject[{node}]', f'out{i} = @deliver[{node}]'] if peer is None else [f'in{i} = @link_{peer}_to_{node}', f'out{i} = @link_{node}_to_{peer}']
        config = [f'x = {(node % COLUMNS) << 17} : i64', f'y = {(node // COLUMNS) << 20} : i64'] + [f'direction{i} = {direction} : i32' for i, (direction, _) in enumerate(p)]
        ir.line(f'gfir.instance @node{node} of @Router{len(p)} {{' + ', '.join(bindings) + '} attributes {parameters = {' + ', '.join(config) + '}}')
    ir.line('gfir.instance @traffic of @Traffic {inject = @inject, deliver = @deliver}')
    ir.end(); ir.end()
    return '\n'.join(ir.lines)+'\n'

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    path = Path(__file__).with_name('mesh.mlir')
    if args.check: assert path.read_text() == render(), 'regenerate mesh.mlir'
    else: path.write_text(render())
