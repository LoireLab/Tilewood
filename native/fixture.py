"""Create a known, private tree to exercise a packaged desktop binary."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    nested = root / "Каталог"
    nested.mkdir()
    data = bytearray(32768)
    (root / "a.jpg").write_bytes(data)
    (nested / "b.jpg").write_bytes(data)
    os.link(root / "a.jpg", root / "link.jpg")
    data[16000] = 1
    (nested / "c.jpg").write_bytes(data)
    if os.name != "nt":
        (nested / "loop").symlink_to(root, target_is_directory=True)
    subprocess.run([str(Path(sys.argv[1]).resolve()), "--smoke-test", tmp],
                   env={**os.environ, "TILEWOOD_EPHEMERAL": "1"}, timeout=45, check=True)
    print("Desktop startup, scan, treemap, allocation and duplicate checks passed.")
