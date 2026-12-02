#!/usr/bin/env python3
"""One functional path: parse -> roundtrip -> emit -> C++11 build -> simulate."""
import json
import pathlib
import shutil
import subprocess
import sys

compiler, output, root = map(pathlib.Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
source = root / "tools/gfir"

def run(args, **kwargs):
    subprocess.run([str(a) for a in args], check=True, **kwargs)

for model in ("pipeline", "containers"):
    path = source / "examples" / (model + ".mlir")
    printed = subprocess.check_output([str(compiler), str(path), "--emit-mlir"], text=True)
    roundtrip = output / (model + ".mlir")
    roundtrip.write_text(printed)
    run([compiler, path, "-o", output / model])
    run([compiler, roundtrip, "-o", output / (model + "-roundtrip")])
    for f in (output / model).iterdir():
        assert f.read_bytes() == (output / (model + "-roundtrip") / f.name).read_bytes(), f.name

# A few errors at the language boundary, without attempting to prove transaction
# safety or duplicating GFSIM's existing runtime queue tests.
pipeline = (source / "examples/pipeline.mlir").read_text()
containers = (source / "examples/containers.mlir").read_text()
bad_inputs = [
    (pipeline.replace('@total::@read()', '@total::@unknown()'), "unknown state method"),
    (pipeline.replace('capacity = 1', 'capacity = 513'), "capacity must be in 1..512"),
    (pipeline.replace('output = @responses', 'output = @requests'), "exactly one producer and one consumer"),
    (pipeline.replace('::@write(%next) : (i32) -> ()', '::@write() : () -> ()'), "call signature mismatch"),
    (containers.replace('%i : i64]::@Get()', '%i : i64]::@Set()'), "const reference cannot call mutable method"),
    (containers.replace('outside = @banks[0]', 'outside = @banks[2]'), "index out of bounds"),
    (containers.replace('arith.addi %v, %one : i64', 'arith.addi %v, %one overflow<nsw> : i64'), "overflow flags"),
    ('''gfir.module @Bad(in %input: i32) {
      gfir.method @Get() -> i32 attributes {const} {
        %v = gfir.call %input::@read() : !gfir.queue<i32, in>, () -> i32
        gfir.return %v : i32
      }
    }''', "const method cannot perform a mutating call"),
]
for i, (text, expected) in enumerate(bad_inputs):
    path = output / f"invalid-{i}.mlir"
    path.write_text(text)
    result = subprocess.run([str(compiler), str(path), "-o", str(output / "invalid")],
                            text=True, capture_output=True)
    assert result.returncode == 1 and expected in result.stderr, result.stderr

(output / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.10)
project(GFIRGenerated LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("{root}" gfsim EXCLUDE_FROM_ALL)
include("${{CMAKE_CURRENT_SOURCE_DIR}}/pipeline/model.cmake")
file(GLOB container_sources "${{CMAKE_CURRENT_SOURCE_DIR}}/containers/*.cpp")
add_library(container_model STATIC ${{container_sources}})
target_link_libraries(container_model PUBLIC gfsim)
target_include_directories(container_model PUBLIC "${{CMAKE_CURRENT_SOURCE_DIR}}/containers")
add_executable(gfir_run "{source}/tests/main.cpp" "{source}/tests/PipelineBench.cpp")
target_link_libraries(gfir_run PRIVATE gfir_generated_model container_model)
''')
run(["cmake", "-S", output, "-B", output / "build", "-DCMAKE_BUILD_TYPE=Debug"])
run(["cmake", "--build", output / "build", "--target", "gfir_run", "-j", "4"])
run([output / "build/gfir_run", output])
trace = json.loads((output / "pipeline.json").read_text())
snapshots = [e["args"] for e in trace["traceEvents"] if e["name"] == "queue_snapshot"]
assert any(e["cycle"] == 3 and e["queue"].endswith("/requests") and e["visible"] == ["2"] for e in snapshots)
trace = json.loads((output / "containers.json").read_text())
snapshots = [e["args"] for e in trace["traceEvents"] if e["name"] == "queue_snapshot"]
assert any(e["cycle"] == 1 and e["staged"] == ["7", "7"] and e["delays"] == [1, 1] for e in snapshots)
assert any(e["cycle"] == 2 and e["visible"] == ["7", "7"] for e in snapshots)
for name in ("pipeline", "containers"):
    dot = (output / (name + ".dot")).read_text()
    assert 'label="method"' in dot and "cluster_" in dot and "cylinder" in dot
    if shutil.which("dot"):
        run(["dot", "-Tsvg", output / (name + ".dot"), "-o", output / (name + ".svg")])
print("GFIR: parse/print, generated C++11, pipeline, containers, references, reset and parallel execution passed")
