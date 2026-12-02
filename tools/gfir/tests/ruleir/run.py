#!/usr/bin/env python3
"""RuleIR -> GFIR -> generated C++11 -> one backpressured simulation."""
import json
import pathlib
import re
import shutil
import subprocess
import sys

rulec, gfirc, output, root = map(pathlib.Path, sys.argv[1:])
source = root / 'tools/gfir'
output.mkdir(parents=True, exist_ok=True)

def run(args, **kw):
    return subprocess.run([str(a) for a in args], check=True, **kw)

model = source / 'examples/ruleir/pipeline.mlir'
printed = subprocess.check_output([str(rulec), str(model), '--emit-mlir'], text=True)
(output / 'roundtrip.mlir').write_text(printed)
run([rulec, output / 'roundtrip.mlir', '-o', output / 'pipeline.mlir'])
run([gfirc, output / 'pipeline.mlir', '-o', output / 'generated'])
# Guard calls remain local to each level; no descendant expansion in Advance.
worker = (output / 'generated/Worker.cpp').read_text()
advance = worker.split('bool Worker::Advance_guard() const')[1].split('\n}\n')[0]
assert 'Process_guard()' in advance and 'Forward_guard' not in advance
relay = (output / 'generated/Relay.cpp').read_text()
assert 'Put_guard(arg0)' in relay and 'Put_body(arg0)' in relay
assert 'ruleir.' not in (output / 'pipeline.mlir').read_text()

# Compile the API fragment too. Its input contains no scf operations, so the
# lowering must load the dialect it introduces rather than rely on the parser.
api = (root / 'docs/API/RuleIR.md').read_text()
fragment = re.search(r'```mlir\n(.*?)\n```', api, re.S).group(1)
doc = output / 'snippet.mlir'
doc.write_text('gfir.module @Snippet(out %output: i32) {\n'
               'gfir.state @enabled : i1 = true\n' + fragment + '\n}\n')
run([rulec, doc, '-o', output / 'snippet.gfir.mlir'])
run([gfirc, output / 'snippet.gfir.mlir', '-o', output / 'snippet'])

# Only focused diagnostics at the new semantic boundary.
text = model.read_text()
bad = [
    (text.replace('gfir.call @self::@Process() : () -> ()',
                  'gfir.call @self::@Advance() : () -> ()'), 'rule bodies call ruleir.method'),
    (text.replace('gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()',
                  'gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()\n'
                  '      gfir.call %input::@pop() : !gfir.queue<i32, in>, () -> ()', 1), 'multiple consumes'),
]
for i, (program, diagnostic) in enumerate(bad):
    path = output / f'invalid-{i}.mlir'
    path.write_text(program)
    result = subprocess.run([str(rulec), str(path)], text=True, capture_output=True)
    assert result.returncode == 1 and diagnostic in result.stderr, result.stderr

(output / 'CMakeLists.txt').write_text(f'''cmake_minimum_required(VERSION 3.10)
project(RuleIRGenerated LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("{root}" gfsim EXCLUDE_FROM_ALL)
include("${{CMAKE_CURRENT_SOURCE_DIR}}/generated/model.cmake")
target_sources(gfir_generated_model PRIVATE "${{CMAKE_CURRENT_SOURCE_DIR}}/snippet/Snippet.cpp")
add_executable(ruleir_run "{source}/tests/ruleir/main.cpp" "{source}/tests/ruleir/RuleBench.cpp")
target_link_libraries(ruleir_run PRIVATE gfir_generated_model)
''')
run(['cmake', '-S', output, '-B', output / 'build', '-DCMAKE_BUILD_TYPE=Debug'])
run(['cmake', '--build', output / 'build', '--target', 'ruleir_run', '-j', '4'])
run([output / 'build/ruleir_run', output])
snapshots = [e['args'] for e in json.loads((output / 'ruleir.json').read_text())['traceEvents']
             if e['name'] == 'queue_snapshot']
assert any(e['queue'].endswith('/responses') and e['staged'] == ['1'] and e['delays'] == [1] for e in snapshots)
assert any(e['cycle'] == 4 and e['queue'].endswith('/requests') and e['visible'] == ['2'] for e in snapshots)
if shutil.which('dot'):
    run(['dot', '-Tsvg', output / 'ruleir.dot', '-o', output / 'ruleir.svg'])
print('RuleIR: hierarchical guards, branches, return values, backpressure and reset passed')
