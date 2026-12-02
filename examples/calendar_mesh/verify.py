#!/usr/bin/env python3
"""Independent cycle oracle for the fixed Calendar; no reference simulator required."""
import csv
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from generate import render

BASE = Path(__file__).resolve().parent
EXE = Path(sys.argv[1]).resolve()
OUT = Path(sys.argv[2]).resolve()


def run(traffic, cycles, stem, status=0):
    result = subprocess.run([EXE, traffic, str(cycles), OUT / (stem + '.dot'),
                             OUT / (stem + '.json')], text=True, capture_output=True)
    assert result.returncode == status, result.stderr
    (OUT / (stem + '.csv')).write_text(result.stdout)
    return [tuple(map(int, row.values())) for row in csv.DictReader(io.StringIO(result.stdout))]


def expected(benchmark=False):
    # Rows: cycle, injected, sent, readable, delivered, faults.
    values = {
        1: (1, 1, 0, 0), 2: (1, 1, 0, 0), 3: (0, 0, 1, 0), 4: (0, 0, 1, 0),
        5: (0, 24, 1, 2 if benchmark else 0),
        6: (0, 24, 1, 0 if benchmark else 2),
        7: (0, 0, 8, 4), 8: (0, 0, 24, 20), 9: (0, 0, 16, 16),
        12: (128, 3145728, 0, 0),
        14: (0, 4325376, 3145728, 320 if benchmark else 0),
        16: (0, 0, 4325376, 40),
    }
    return [(t, *values.get(t, (0, 0, 0, 0)), 0) for t in range(256)]


def snapshots(name):
    events = json.loads((OUT / (name + '.json')).read_text())['traceEvents']
    return {(e['args']['cycle'], e['args']['queue'].split('/')[-1]): e['args']
            for e in events if e['name'] == 'queue_snapshot'}


assert (BASE / 'mesh.mlir').read_text() == render(), 'regenerate mesh.mlir'
subprocess.run([EXE, '--self-test', BASE / 'benchmark.tsv'], check=True)
demo = run(BASE / 'traffic.tsv', 21, 'demo')
bench = run(BASE / 'benchmark.tsv', 256, 'benchmark')
assert demo == expected()[:21]
assert bench == expected(True)
for rows, deliveries in [(demo, 7), (bench, 9)]:
    totals = [sum(row[i].bit_count() for row in rows) for i in (1, 2, 4)]
    assert totals == [3, 10, deliveries], totals

state = snapshots('demo')
assert len(state) == 22 * 24
# Snapshot cycle counts completed Steps; CSV labels the decision before Xfer.
assert state[2, 'link_0_1']['staged'] == [str((1 << 18) | 0x33a)]
assert state[2, 'link_0_1']['delays'] == [1]
assert state[3, 'link_0_1']['visible'] == [str((1 << 18) | 0x33a)]
assert state[3, 'link_0_1']['staged'] == [str((1 << 18) | 0x33e)]
assert state[5, 'link_0_1']['visible'] == [str((1 << 18) | 0x33a), str((1 << 18) | 0x33e)]
assert state[6, 'link_1_4']['delays'] == [2]
assert state[7, 'link_1_4']['delays'] == [1, 2]
assert state[8, 'link_1_4']['visible'] == [str((1 << 18) | 0x33a)]

# Node 8 misses its slot; node 6's otherwise valid send and pop must both abort.
fault = OUT / 'fault.tsv'
fault.write_text('1 0 1 33a\n2 0 1 33e\n12 7 1 a0c0\n')
rows = run(fault, 21, 'fault', 2)
assert rows[-1] == (14, 0, 0, 1 << 20, 0, 1 << 8)
state = snapshots('fault')
header = str((1 << 18) | 0xa0c0)
assert state[14, 'link_7_6']['visible'] == [header]
assert state[15, 'link_7_6']['visible'] == [header]
assert state[15, 'link_6_3']['staged'] == []
assert state[15, 'link_6_3']['visible'] == []

wrong = OUT / 'wrong_opcode.tsv'
wrong.write_text('1 0 2 33a\n2 0 1 33e\n12 7 1 2acc0\n')
rows = run(wrong, 21, 'wrong_opcode', 2)
assert rows[-1] == (1, 0, 0, 0, 0, 1)

dot = (OUT / 'demo.dot').read_text()
assert dot.count('shape=cylinder') == 24
assert dot.count('label="method"') == 10
if shutil.which('dot'):
    subprocess.run(['dot', '-Tsvg', OUT / 'demo.dot', '-o', OUT / 'mesh.svg'], check=True)
print('PASS: two full traces, FIFO latency/order, global fault cancellation, opcode fault, topology')
