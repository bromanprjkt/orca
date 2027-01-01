"""Keep the main build graph independent of distribution package assembly."""

import ast
from html.parser import HTMLParser
import json
from pathlib import Path
import re
import unittest
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]


class SourceBoundaryTests(unittest.TestCase):
    def test_build_scripts_and_workflows_never_fetch_distribution_packages(self):
        for folder in ('scripts/build', 'scripts/validation', '.github/workflows', 'build/native', 'build/toolchain'):
            for path in (ROOT / folder).rglob('*'):
                if path.suffix not in ('.py', '.json', '.yml', '.mk'):
                    continue
                text = path.read_text()
                with self.subTest(path=str(path.relative_to(ROOT))):
                    self.assertNotIn('dl-cdn.alpinelinux.org', text)
                    self.assertNotIn('apk-tools-static', text)
                    self.assertNotRegex(text, r'https://[^\s"\']+\.apk\b')

    def test_retired_build_entry_points_are_absent(self):
        for name in ('scripts/build/alpine_sysroot.py', 'scripts/build/rootfs.py', 'scripts/build/qt_runtime.py',
                     'scripts/build/shell_arm64.py', 'build/rootfs/alpine.json', 'build/qt/alpine.json',
                     'build/security/openssl.json', '.github/workflows/build-rootfs.yml'):
            with self.subTest(path=name):
                self.assertFalse((ROOT / name).exists())
        self.assertFalse(any((ROOT / 'ui/shell').glob('*.qml')))

    def test_kernel_import_graph_has_no_target_package_resolver(self):
        for name in ('kernel', 'toolchain', 'source_tools', 'native_base', 'host_tools', 'native_boot', 'native_ui_boot'):
            path = ROOT / 'scripts/build' / (name + '.py')
            tree = ast.parse(path.read_text())
            for node in ast.walk(tree):
                modules = ([x.name for x in node.names] if isinstance(node, ast.Import) else
                           [node.module] if isinstance(node, ast.ImportFrom) else [])
                for module in modules:
                    self.assertNotIn(module, ('alpine_sysroot', 'arm64_probe', 'rootfs', 'qt_runtime', 'shell_arm64'))
        recipe = json.loads((ROOT / 'build/native/source-base.json').read_text())
        self.assertFalse(recipe['prebuilt_distribution_packages'])
        self.assertFalse(recipe['qt'])

    def test_readme_logo_and_html_navigation_are_local_and_present(self):
        class Links(HTMLParser):
            def handle_starttag(self, tag, attrs):
                for key, value in attrs:
                    if key in ('src', 'href') and value and not value.startswith(('https://', 'http://')):
                        path = (ROOT / value.split('#', 1)[0]).resolve()
                        if not path.is_relative_to(ROOT) or not path.is_file():
                            raise ValueError('missing README asset or navigation target')
        text = (ROOT / 'README.md').read_text()
        Links().feed(text)
        self.assertIn('documentation/assets/orca.svg', text)
        logo = ET.parse(ROOT / 'documentation/assets/orca.svg').getroot()
        self.assertEqual(logo.attrib['viewBox'], '0 0 36 28')
        self.assertEqual(len(logo), 2)
