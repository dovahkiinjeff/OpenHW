"""Install the reviewed OpenHW ship art and generate owned beam sprites locally."""
from io import BytesIO
import os
from pathlib import Path
import re
import shutil


SHIP_ART_ROOT = 'Content/openhw-ship-art'
SHIP_ART_PATTERN = re.compile(
    r'(?:Data/Ships/Mimic/LOD0/(?:sMimic\.geo|smi_\d+(?:_[a-zA-Z0-9]+)?\.(?:dds|lif))'
    r'|Data/Ships/TestSphereShip/(?:mound\.fxdata|sphere_(?:cavity|hull|muzzle|tracks)(?:_[a-zA-Z0-9]+)?\.(?:dds|lif))'
    r'|R1/(?:TestSphereShip\.(?:lod|shp)|TestSphereShip/RL0/LOD0/TestSphereShip\.(?:geo|mex)))',
    re.IGNORECASE)
BEAM_PATH = 'Data/Ships/TestSphereShip/beam.fxrgba'
BEAM_MAGIC = b'SPHFX01\0'
BEAM_BYTES = 8 + 9*128*128*4


def verify_ship_art(name, row):
    prefix = SHIP_ART_ROOT+'/'
    if not name.startswith(prefix) or not SHIP_ART_PATTERN.fullmatch(name[len(prefix):]):
        raise ValueError('Unapproved OpenHW ship art: '+name)
    if row.get('source') not in ('Mimic authored detail', 'Test Sphere Ship original model and materials'):
        raise ValueError('Missing ship art provenance: '+name)


def install_ship_art(root):
    source = root/'Development'/SHIP_ART_ROOT
    if not source.is_dir():
        return
    for path in source.rglob('*'):
        if not path.is_file():
            continue
        relative = path.relative_to(source)
        if not SHIP_ART_PATTERN.fullmatch(relative.as_posix()):
            raise ValueError('Unexpected OpenHW ship file: '+str(relative))
        target = root/relative
        target.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(path,target)


def needs_beam(root):
    target = root/BEAM_PATH
    if not (target.parent/'mound.fxdata').is_file():
        return False
    if not target.is_file() or target.stat().st_size != BEAM_BYTES:
        return True
    with target.open('rb') as stream:
        return stream.read(len(BEAM_MAGIC)) != BEAM_MAGIC


def prepare_beam(root, remastered):
    if not needs_beam(root):
        return
    from PIL import Image
    from extract_remastered_big import BigArchive
    archive = BigArchive(Path(remastered)/'Homeworld2.big')
    frames = [f'super_beam/sbeam_small_{index:05d}.tga' for index in range(7)]
    frames.extend(('super_beam/sbeam_glow.tga', 'muzzle_flashes/fiery_head_ring_white.tga'))
    target = root/BEAM_PATH
    pending = target.with_suffix('.fxrgba.pending')
    with pending.open('wb') as stream:
        stream.write(BEAM_MAGIC)
        for name in frames:
            with Image.open(BytesIO(archive.read('art/fx/'+name))) as source:
                stream.write(source.convert('RGBA').resize((128,128),Image.Resampling.LANCZOS).tobytes())
    if pending.stat().st_size != BEAM_BYTES:
        raise ValueError('Incomplete Test Sphere Ship beam texture import')
    os.replace(pending,target)
