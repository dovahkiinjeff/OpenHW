"""Verify native shader migration preserves owned scene data and rollback."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import repair_installed_backgrounds as migration


class VulkanBackgroundMigration(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)/'game'
        self.output = Path(self.temporary.name)/'staged'
        self.shaders = Path(self.temporary.name)/'owned/shaders'
        (self.root/'RemasteredBackgrounds').mkdir(parents=True)
        (self.shaders/'gl_prog').mkdir(parents=True)
        (self.shaders/'gl_prog/bg_planet.prog').write_text('owned')
        self.dxbc = b'DXBC'+bytes(range(28))
        self.dual = b'RMBC1\0\0\0'+struct.pack('<II',len(self.dxbc),32)+self.dxbc+b'\x03\x02\x23\x07'+bytes(28)
        self.prefix = b'RMSC3\0\0\0'+struct.pack('<III',1,1,1)+struct.pack('<III',1,1,4)+b'RGBA'
        self.tail = b'owned geometry, material parameters and animation'
        self.originals = {}
        for mission in (1,2):
            path = self.root/f'RemasteredBackgrounds/mission{mission:02d}_scene.bin'
            path.write_bytes(self.prefix+struct.pack('<I',len(self.dxbc))+self.dxbc+self.tail)
            self.originals[path] = path.read_bytes()
        self.compile = patch.object(migration,'native_program',return_value=self.dual)
        self.translate = patch.object(migration,'translated_shader',return_value=('owned source',None))
        self.compile.start();self.translate.start()
        self.addCleanup(self.compile.stop);self.addCleanup(self.translate.stop)

    def test_stage_preserves_every_nonprogram_byte_and_directx_program(self):
        self.assertTrue(migration.needs_repair(self.root))
        rows = migration.stage(self.root,self.shaders,self.output)
        self.assertEqual(len(rows),2)
        for path, original in self.originals.items():
            self.assertEqual(path.read_bytes(),original)
            staged = self.output/'RemasteredBackgrounds'/path.name
            with staged.open('rb') as stream:
                begin,end,codes = migration.program_records(stream)
                stream.seek(end)
                self.assertEqual(stream.read(),self.tail)
            self.assertEqual(staged.read_bytes()[:begin],self.prefix)
            self.assertEqual(codes,[self.dual])
            self.assertEqual(codes[0][16:16+len(self.dxbc)],self.dxbc)
        self.assertFalse(migration.needs_repair(self.output))

    def test_unknown_material_is_rejected_without_replacing_installed_files(self):
        self.compile.stop()
        with patch.object(migration,'native_program',return_value=self.dual.replace(self.dxbc,b'DXBC'+bytes(28))):
            with self.assertRaisesRegex(ValueError,'no matching owned source'):
                migration.stage(self.root,self.shaders,self.output)
        for path,original in self.originals.items():
            self.assertEqual(path.read_bytes(),original)

    def test_failed_commit_restores_previously_replaced_scene(self):
        real_replace = migration.os.replace
        calls = []
        def replace(source,target):
            calls.append(target)
            if len(calls)==2:
                raise OSError('simulated write failure')
            return real_replace(source,target)
        with patch('portable_setup.collection_paths',return_value=(self.shaders.parent,Path('unused'))),patch.object(migration.os,'replace',side_effect=replace):
            with self.assertRaisesRegex(OSError,'simulated write failure'):
                migration.repair(self.root,selected=self.shaders.parent,work=self.output)
        for path,original in self.originals.items():
            self.assertEqual(path.read_bytes(),original)
        self.assertFalse(list(self.root.rglob('*.native-pending')))


if __name__=='__main__':
    unittest.main()
