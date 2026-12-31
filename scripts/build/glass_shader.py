"""Check the original glass shader source and its portable Qt shader bundle."""

import hashlib
import json
from pathlib import Path

from alpine_sysroot import require
from arm64_probe import ROOT

SPEC = ROOT / "build/qt/glass.json"


def verify(root=ROOT, spec=SPEC):
    info = json.loads(Path(spec).read_text())
    require(info["schema"] == 1, "unknown glass shader manifest")
    for kind, name in (("source", "glass.frag"), ("bundle", "glass.frag.qsb")):
        entry = info[kind]
        require(entry["path"] == "ui/shell/shaders/" + name, "unexpected glass shader path")
        path = Path(root) / entry["path"]
        require(path.is_file() and not path.is_symlink(), "missing glass shader " + kind)
        with path.open("rb") as file:
            digest = hashlib.file_digest(file, "sha256").hexdigest()
        require(digest == entry["sha256"], "glass shader " + kind + " changed, rebake and update its manifest")
    return info


if __name__ == "__main__":
    verify()
    print("Glass shader source and bundle verified")
