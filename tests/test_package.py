import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
import zipfile
ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('package',ROOT/'scripts/package_levipack.py')
package=importlib.util.module_from_spec(spec);spec.loader.exec_module(package)
class PackageTests(unittest.TestCase):
 def setUp(self):
  self.directory=tempfile.TemporaryDirectory();self.root=Path(self.directory.name)
  for name in ('icon.png','font.ttf'):(self.root/name).write_bytes(b'test resource')
  self.header=self.root/'Version.hpp'
  self.header.write_text('\n'.join(f'inline constexpr std::string_view {k} = {json.dumps(v,ensure_ascii=False)};' for k,v in {'Name':'LeviClef','Author':'João','Description':'Teste de fabricação','Version':'dev'}.items()))
  header=bytearray(64);header[:6]=b'\x7fELF\x02\x01';struct.pack_into('<HH',header,16,3,183)
  self.library=self.root/'lib.so';self.library.write_bytes(header)
  self.output=self.root/'test.levipack'
 def tearDown(self):self.directory.cleanup()
 def build(self):package.write_package(self.library,self.root/'icon.png',self.root/'font.ttf',self.header,self.output)
 def test_utf8_and_archive_content(self):
  self.build()
  with zipfile.ZipFile(self.output) as archive:
   self.assertEqual(json.loads(archive.read('manifest.json'))['author'],'João')
   self.assertEqual(set(archive.namelist()),{'manifest.json','liblevibatone.so','icon.png','resources/minecraft.ttf','licenses/LICENSE','licenses/COPYING.GPLv3','licenses/NOTICE','licenses/CREDITS.md','licenses/BedrockTools-MIT.txt','licenses/AltoClef-MIT.txt'})
   self.assertIn(b"Copyright (c) 2026 RadiantByte",archive.read("licenses/BedrockTools-MIT.txt"))
   self.assertIsNone(archive.testzip())
 def test_rejects_wrong_architecture_without_destroying_previous_package(self):
  self.output.write_bytes(b'previous package');header=bytearray(self.library.read_bytes());struct.pack_into('<H',header,18,62);self.library.write_bytes(header)
  with self.assertRaises(ValueError):self.build()
  self.assertEqual(self.output.read_bytes(),b'previous package')
 def test_rejects_missing_metadata(self):
  self.header.write_text('')
  with self.assertRaises(ValueError):self.build()
  self.assertFalse(self.output.exists())
if __name__=='__main__':unittest.main()
