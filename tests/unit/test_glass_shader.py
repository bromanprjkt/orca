import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts/build"))
import glass_shader


class GlassShaderTests(unittest.TestCase):
    def test_locked_source_and_bundle(self):
        self.assertEqual(glass_shader.verify()["baker"]["glsl"], ["100 es", "120", "150"])

    def test_modified_or_missing_assets_rejected(self):
        for kind in ("source", "bundle"):
            with self.subTest(kind=kind), tempfile.TemporaryDirectory() as tmp:
                folder = Path(tmp)
                info = json.loads(glass_shader.SPEC.read_text())
                for entry in (info["source"], info["bundle"]):
                    dest = folder / entry["path"]
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copyfile(ROOT / entry["path"], dest)
                asset = folder / info[kind]["path"]
                asset.write_bytes(asset.read_bytes() + b"changed")
                with self.assertRaisesRegex(ValueError, "glass shader " + kind + " changed"):
                    glass_shader.verify(folder)
                asset.unlink()
                with self.assertRaisesRegex(ValueError, "missing glass shader " + kind):
                    glass_shader.verify(folder)

    def test_paths_are_confined(self):
        with tempfile.TemporaryDirectory() as tmp:
            spec = Path(tmp) / "glass.json"
            info = json.loads(glass_shader.SPEC.read_text())
            info["source"]["path"] = "../../outside.frag"
            spec.write_text(json.dumps(info))
            with self.assertRaisesRegex(ValueError, "unexpected glass shader path"):
                glass_shader.verify(spec=spec)
