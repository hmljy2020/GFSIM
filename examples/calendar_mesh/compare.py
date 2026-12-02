#!/usr/bin/env python3
"""Compare two built Calendar models: status, CSV and complete queue snapshots."""
from pathlib import Path
import argparse
import json
import random
import subprocess


def is_tree(mask, source):
    if not mask & (1 << source):
        return False
    vertices = [n for n in range(9) if mask & (1 << n)]
    edges = [(a, b) for a in vertices for b in vertices
             if a < b and abs(a // 3 - b // 3) + abs(a % 3 - b % 3) == 1]
    seen = {source}
    for _ in range(9):
        for a, b in edges:
            if a in seen:
                seen.add(b)
            if b in seen:
                seen.add(a)
    return len(edges) + 1 == len(vertices) and len(seen) == len(vertices)


def route(mask, land):
    return sum((2 + bool(land & (1 << n))) << (2 * n)
               for n in range(9) if mask & (1 << n))


def cases():
    for variant in range(32):
        p0 = sum(1 << n for n in (0, 1, 2, 4))
        p7 = sum(1 << n for n in (3, 5, 6, 7, 8))
        l0 = sum(1 << n for i, n in enumerate((0, 1, 2, 4)) if variant & (1 << i))
        l7 = sum(1 << n for i, n in enumerate((3, 5, 6, 7, 8)) if variant & (1 << i))
        yield f'1 0 1 {route(p0, l0):x}\n2 0 1 {route(p0, l0 ^ p0):x}\n12 7 1 {route(p7, l7):x}\n'
    rng = random.Random(412)
    trees = {src: [m for m in range(512) if is_tree(m, src)] for src in (0, 7)}
    for _ in range(96):
        masks = [rng.choice(trees[src]) for src in (0, 0, 7)]
        yield ''.join(f'{t} {src} 1 {route(m, rng.randrange(512)):x}\n'
                      for t, src, m in zip((1, 2, 12), (0, 0, 7), masks))
    for opcode in range(2, 7):
        yield f'1 0 {opcode} 33a\n2 0 1 33e\n12 7 1 2acc0\n'
    yield ''
    yield '1 0 1 33a\n'
    yield '1 0 1 33a\n2 0 1 33e\n'
    yield '1 0 1 33a\n2 0 1 33e\n12 7 1 a0c0\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('before', type=Path)
    parser.add_argument('after', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    total = 0
    for i, data in enumerate(cases()):
        path = args.output / f'case{i}.tsv'
        path.write_text(data)
        results = []
        for name, exe in [('before', args.before), ('after', args.after)]:
            trace = args.output / f'{name}.json'
            r = subprocess.run([exe.resolve(), path, '21', args.output / f'{name}.dot', trace],
                               text=True, capture_output=True)
            assert r.returncode in (0, 2), (i, name, r.stderr)
            results.append((r.returncode, r.stdout, json.loads(trace.read_text())))
        assert results[0] == results[1], f'mismatch in case {i}: {path}'
        total += 1
    summary = f'PASS: {total} inputs; exit status, CSV and complete queue trace JSON match\n'
    (args.output / 'summary.txt').write_text(summary)
    print(summary, end='')
