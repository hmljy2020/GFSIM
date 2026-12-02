#!/usr/bin/env python3
import json
from pathlib import Path
import re
import subprocess
import sys
sys.dont_write_bytecode = True
from generate import render
exe, out = map(Path, sys.argv[1:])
assert Path(__file__).with_name('mesh.mlir').read_text() == render()
out.mkdir(parents=True, exist_ok=True)
subprocess.run([exe, '--check', out], check=True)
assert (out/'native.tsv').read_text() == (out/'ruleir.tsv').read_text()
def snapshots(path, packed):
    result = {}
    for event in json.loads(path.read_text())['traceEvents']:
        if event['name'] != 'queue_snapshot': continue
        a = event['args']
        name = a['queue'].split('/')[-1]
        name = re.sub(r'\[(\d+)\]', r'_\1', name)
        def packets(values):
            if not packed: return values
            decoded = []
            for value in values:
                v = int(value)
                decoded.append(f'id={v & 2047} src={(v >> 11) & 63} dst={(v >> 17) & 63} hops={(v >> 23) & 15}')
            return decoded
        result[a['cycle'], name] = (packets(a['visible']), packets(a['staged']), a['delays'])
    return result
before, after = snapshots(out/'native.json', False), snapshots(out/'ruleir.json', True)
assert before.keys() == after.keys()
for key in before: assert before[key] == after[key], (key, before[key], after[key])
print(f'PASS: {len(before)} queue/cycle snapshots match (visible, staged and delays)')
