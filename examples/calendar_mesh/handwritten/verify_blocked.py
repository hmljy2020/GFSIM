#!/usr/bin/env python3
"""Depth-one admission must retain the first flit and reject the second."""
import csv
import io
import json
from pathlib import Path
import subprocess
import sys

exe, out = Path(sys.argv[1]), Path(sys.argv[2])
traffic = Path(__file__).resolve().parents[1] / 'traffic.tsv'
trace = out / 'blocked.json'
run = subprocess.run([exe, traffic, '21', out / 'blocked.dot', trace],
                     text=True, capture_output=True)
assert run.returncode == 2, run.stderr
rows = list(csv.DictReader(io.StringIO(run.stdout)))
assert tuple(map(int, rows[-1].values())) == (2, 0, 0, 0, 0, 1)
snapshots = {
    (e['args']['cycle'], e['args']['queue'].split('/')[-1]): e['args']
    for e in json.loads(trace.read_text())['traceEvents']
    if e['name'] == 'queue_snapshot'
}
header = str((1 << 18) | 0x33a)
assert snapshots[2, 'link_0_1']['staged'] == [header]
assert snapshots[2, 'link_0_1']['delays'] == [1]
assert snapshots[3, 'link_0_1']['visible'] == [header]
assert snapshots[3, 'link_0_1']['staged'] == []
assert all(snapshots[3, f'link_{a}_{b}']['visible'] == []
           and snapshots[3, f'link_{a}_{b}']['staged'] == []
           for a, b in ((1, 2), (1, 4)))
print('PASS: depth-one blocking preserves the first header and cancels writes')
