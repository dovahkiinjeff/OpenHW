"""Stage native Vulkan programs for existing, locally owned RMSC3 scenes.

Only the shader-program records change. Textures, geometry, animation, material
parameters and player files are copied byte for byte. Unknown DXBC is rejected;
we never replace a custom material with an unrelated shader.
"""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import struct
import os
import uuid

from translate_remastered_shaders import translated_shader, native_program

PROGRAMS = ('bg_atmos', 'bg_atmosmelt', 'bg_atmosmelted', 'bg_cosmic',
            'bg_cosmic_a', 'bg_cosmic_an', 'bg_moon', 'bg_planet',
            'bg_planetmelt', 'bg_planetmelted', 'bg_planetoid')


def program_records(stream):
    size = stream.seek(0, 2)
    stream.seek(0)
    header = stream.read(20)
    if len(header) != 20 or header[:8] != b'RMSC3\0\0\0' or size > 512*1024*1024:
        raise ValueError('Invalid owned background scene')
    textures, programs, draws = struct.unpack_from('<III', header, 8)
    if textures > 4096 or programs > 128 or draws > 65536:
        raise ValueError('Invalid owned background scene counts')
    for _ in range(textures):
        row = stream.read(12)
        if len(row) != 12:
            raise ValueError('Truncated background texture')
        width, height, length = struct.unpack('<III', row)
        if not width or not height or length != width*height*4 or stream.tell()+length > size:
            raise ValueError('Invalid background texture')
        stream.seek(length, 1)
    start, codes = stream.tell(), []
    for _ in range(programs):
        row = stream.read(4)
        if len(row) != 4:
            raise ValueError('Truncated background program')
        length, = struct.unpack('<I', row)
        if not 32 <= length <= 2*1024*1024 or stream.tell()+length > size:
            raise ValueError('Invalid background program size')
        codes.append(stream.read(length))
    return start, stream.tell(), codes


def needs_repair(root):
    for path in (Path(root)/'RemasteredBackgrounds').glob('mission*_scene.bin'):
        with path.open('rb') as stream:
            if any(code[:8] != b'RMBC1\0\0\0' for code in program_records(stream)[2]):
                return True
    return False


def stage(root, shaders, output):
    root, shaders, output = Path(root), Path(shaders), Path(output)
    output.mkdir(parents=True, exist_ok=True)
    mapping = {}
    for name in PROGRAMS:
        source, _ = translated_shader(shaders, name)
        code = native_program(source, output)
        directx_size, = struct.unpack_from('<I', code, 8)
        mapping[hashlib.sha256(code[16:16+directx_size]).digest()] = code
    receipt = []
    for path in sorted((root/'RemasteredBackgrounds').glob('mission*_scene.bin')):
        with path.open('rb') as stream:
            start, end, programs = program_records(stream)
            replaced = []
            for code in programs:
                if code[:8] == b'RMBC1\0\0\0':
                    replaced.append(code)
                elif code[:4] == b'DXBC' and hashlib.sha256(code).digest() in mapping:
                    replaced.append(mapping[hashlib.sha256(code).digest()])
                else:
                    raise ValueError(f'{path.name}: material has no matching owned source shader')
            target = output/'RemasteredBackgrounds'/path.name
            target.parent.mkdir(parents=True, exist_ok=True)
            with target.open('wb') as destination:
                stream.seek(0)
                remaining = start
                while remaining:
                    block = stream.read(min(1024*1024, remaining))
                    if not block:
                        raise ValueError('Background changed during repair')
                    destination.write(block)
                    remaining -= len(block)
                for code in replaced:
                    destination.write(struct.pack('<I', len(code)))
                    destination.write(code)
                stream.seek(end)
                shutil.copyfileobj(stream, destination, 1024*1024)
        digest = hashlib.sha256()
        with target.open('rb') as stream:
            for block in iter(lambda: stream.read(1024*1024), b''):
                digest.update(block)
        receipt.append(dict(path=target.relative_to(output).as_posix(), sha256=digest.hexdigest()))
    if not receipt:
        raise ValueError('No installed background scenes found')
    (output/'native-background-shaders.json').write_text(json.dumps(dict(recipe=1, files=receipt), indent=2), encoding='utf-8')
    return receipt


def repair(root, selected=None, work=None):
    """Upgrade existing owned scenes before a Vulkan launch, preserving DXBC.

    The exact original program hash must match. Prepare every file before
    replacing any; retain rollback copies and restore them on commit failure.
    """
    root = Path(root).resolve()
    if not needs_repair(root):
        return []
    from portable_setup import collection_paths
    if not selected:
        for name in ('Development/build-source-receipt.json', 'Development/SetupSources/source-receipt.json'):
            try:
                receipt = json.loads((root/name).read_text(encoding='utf-8'))
                for key in ('remastered', 'collection', 'source'):
                    if receipt.get(key):
                        try:
                            collection_paths(receipt[key])
                            selected = receipt[key]
                            break
                        except (OSError, ValueError):
                            pass
            except (OSError, ValueError):
                pass
            if selected:
                break
    if not selected:
        raise ValueError('Native Vulkan backgrounds need the owned Remastered source. Reimport the owned Collection before selecting Vulkan.')
    remastered, _ = collection_paths(selected)
    work = Path(work) if work else root/'Development/Temp/NativeBackgrounds'/uuid.uuid4().hex
    work.mkdir(parents=True, exist_ok=True)
    shaders = remastered/'shaders'
    if not (shaders/'gl_prog/bg_planet.prog').is_file():
        shaders = work/'owned-programs/shaders'
        from extract_remastered_big import BigArchive
        archive = BigArchive(remastered/'Homeworld2.big')
        for name in sorted(archive.entries):
            if name.startswith(('shaders/gl_prog/bg_', 'shaders/gl_surf/bg_')):
                target = shaders.parent/name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(archive.read(name))
    rows = stage(root, shaders, work/'staged')
    originals, applied = {}, []
    for row in rows:
        relative = Path(row['path'])
        original, recovery = root/relative, work/'backup'/relative
        recovery.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(original, recovery)
        originals[row['path']] = hashlib.sha256(recovery.read_bytes()).digest()
    try:
        for row in rows:
            relative = Path(row['path'])
            original, prepared = root/relative, work/'staged'/relative
            if hashlib.sha256(original.read_bytes()).digest() != originals[row['path']]:
                raise ValueError('Background changed while preparing native Vulkan programs')
            pending = original.with_name(original.name+'.native-pending')
            try:
                shutil.copy2(prepared, pending)
                os.replace(pending, original)
                applied.append(relative)
            finally:
                pending.unlink(missing_ok=True)
    except BaseException:
        for relative in reversed(applied):
            shutil.copy2(work/'backup'/relative, root/relative)
        raise
    return rows


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--shaders', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    arguments = parser.parse_args()
    print(json.dumps(stage(arguments.root, arguments.shaders, arguments.output), indent=2))
