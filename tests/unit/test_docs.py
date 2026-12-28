from pathlib import Path
import re
import unittest
from urllib.parse import urldefrag

ROOT = Path(__file__).resolve().parents[2]


class DocumentationTests(unittest.TestCase):
    def test_local_references(self):
        for base in (ROOT, ROOT / "documentation", ROOT / "prompts", ROOT / "anti-slop"):
            for doc in base.glob("*.md"):
                content = doc.read_text()
                self.assertEqual(content.count(chr(96) * 3) % 2, 0, str(doc))
                for link in re.findall(r"\]\(([^)]+)\)", content):
                    if link.startswith(("https://", "http://")):
                        continue
                    path, anchor = urldefrag(link)
                    target = (doc.parent / path).resolve() if path else doc
                    with self.subTest(doc=doc.name, link=link):
                        self.assertTrue(target.is_relative_to(ROOT) and target.is_file())
                        if anchor:
                            headings = re.findall(r"^#{1,6} (.+)$", target.read_text(), re.M)
                            slugs = {re.sub(r"[^\w -]", "", h.lower()).replace(" ", "-")
                                     for h in headings}
                            self.assertIn(anchor, slugs)
