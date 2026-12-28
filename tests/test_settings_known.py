"""A setting that the code reads or the guide names must be one that `!set` knows."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SettingsKnown(unittest.TestCase):
    def setUp(self):
        text = (ROOT / 'src/bot/Settings.cpp').read_text(encoding='utf-8')
        defaults = text[text.index('kDefaults{'):text.index('};', text.index('kDefaults{'))]
        self.known = set(re.findall(r'\{\s*"(\w+)"\s*,', defaults))

    def test_read_by_the_code(self):
        for path in sorted((ROOT / 'src').rglob('*.[ch]pp')):
            for key in re.findall(r'get(?:Bool|Int|Double|Float|String)\("(\w+)"', path.read_text(encoding='utf-8')):
                with self.subTest(file=path.name, key=key):
                    self.assertIn(key, self.known)

    def test_named_in_the_guide(self):
        for path in [ROOT / 'README.md', *sorted((ROOT / 'docs').glob('*.md'))]:
            for key in re.findall(r'!set (\w+)', path.read_text(encoding='utf-8')):
                with self.subTest(file=path.name, key=key):
                    self.assertIn(key, self.known)


if __name__ == '__main__':
    unittest.main()
