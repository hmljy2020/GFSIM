"""验证第二课生成的真实 JSON：可见/暂存内容和时间线事件。"""
import json
import sys
from pathlib import Path

events = json.loads(Path(sys.argv[1]).read_text())["traceEvents"]
snapshots = [e for e in events if e.get("name") == "queue_snapshot"]
assert {e["ts"] for e in snapshots} == set(range(10))
assert any(e["args"]["staged"] for e in snapshots)
assert any(e["args"]["visible"] for e in snapshots)
assert any(e.get("ph") == "X" and e.get("name") == "forward" for e in events)
assert all(not e["args"]["visible"] and not e["args"]["staged"]
           for e in snapshots if e["ts"] == 9)
