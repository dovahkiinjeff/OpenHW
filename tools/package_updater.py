"""Build Updater.exe using an installed game's existing frozen Python support."""
from pathlib import Path
import argparse
import hashlib
import io
import json
import marshal
import re
import shutil
import struct
import sys
import sysconfig
import zipfile
import zlib


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source','installed','bootstrap','pyinstaller-modules','output','work'):
        parser.add_argument('--'+name, type=Path, required=True)
    parser.add_argument('--launcher',action='store_true')
    parser.add_argument('--bundle',type=Path)
    parser.add_argument('--runtime-support',type=Path,
                        help='The matching frozen setup Development directory')
    args = parser.parse_args(); sys.path.insert(0,str(args.pyinstaller_modules.resolve()))
    from PyInstaller.archive.readers import CArchiveReader
    from PyInstaller.archive.writers import CArchiveWriter
    from PyInstaller.loader.pyimod01_archive import ZlibArchiveReader
    source = args.source.resolve(); args.work.mkdir(parents=True, exist_ok=True)
    component = 'LAUNCHER' if args.launcher else 'UPDATER'
    header = (source/'tools/UpdaterVersion.h').read_text(encoding='utf-8')
    version = re.search(rf'^#define OPENHW_{component}_VERSION "([0-9.]+)"$', header, re.MULTILINE)[1]
    module_file = source/'tools'/f'openhw_{component.lower()}.py'
    module_version = re.search(r"^(?:UPDATER_)?VERSION = '([0-9.]+)'$",
                              module_file.read_text(encoding='utf-8'), re.MULTILINE)
    if not module_version or module_version[1] != version:
        raise ValueError(component + ' version mismatch')
    original = args.installed/'Development/Installer/OpenHW-SetupEngine.exe'
    support = args.runtime_support or original.parent/'Development'
    if not all((support/name).is_file() for name in ('python312.dll','_ssl.pyd','base_library.zip')):
        raise ValueError('Matching frozen setup libraries are required')
    engine = original.read_bytes(); pkg = CArchiveReader(str(original))
    name = next(n for n,r in pkg.toc.items() if r[4] == 'z')
    pyz_path = args.work/'original.pyz'; pyz_path.write_bytes(pkg.extract(name))
    pyz = ZlibArchiveReader(str(pyz_path), check_pymagic=True); raw = pyz_path.read_bytes()
    required = ('urllib.request','ssl','tkinter','zipfile','ctypes','generate_mission_skies')
    if any(module not in pyz.toc for module in required): raise ValueError('Installer runtime is missing required modules')
    modules=['openhw_updater','release_sky_lighting','release_mission_authoring','release_ship_art','release_content_policy']
    modules+=['openhw_launcher','openhw_launcher_ui','launcher_settings','launcher_languages','openhw_diagnostics']
    modules+=['repair_installed_backgrounds','translate_remastered_shaders']
    replacements = {module:compile((source/'tools'/(module+'.py')).read_text(encoding='utf-8'),module+'.py','exec')
                    for module in modules}
    # Some build runtimes ship an SSL policy certificate beside ssl.py.
    # Preserve that policy file: importing ssl succeeds without it, but
    # constructing the first verified HTTPS context otherwise raises ENOENT.
    ssl_policy = None
    if b'codex-rejected-cas.pem' in marshal.dumps(pyz.extract('ssl')):
        candidates = (args.installed/'Development/Installer/Development/codex-rejected-cas.pem',
                      Path(sysconfig.get_path('stdlib'))/'codex-rejected-cas.pem')
        ssl_policy = next((path for path in candidates if path.is_file()), None)
        if ssl_policy is None: raise ValueError('The frozen SSL module requires its build-runtime certificate policy file')
    for module in ('tkinter.ttk','tkinter.messagebox','tkinter.filedialog','tkinter.simpledialog','tkinter.commondialog','extract_vanilla_ship_textures'):
        if module not in pyz.toc: raise ValueError('Launcher runtime is missing '+module)
    # The installer never used the native color picker, so its frozen
    # standard library does not include this module. Bundle it explicitly.
    for module in ('tkinter.colorchooser','tkinter.font','ctypes.wintypes'):
        if module not in pyz.toc:
            relative=module.replace('.','/')+'.py'
            library=Path(sysconfig.get_path('stdlib'))/relative
            replacements[module]=compile(library.read_text(encoding='utf-8'),relative,'exec')
    new = io.BytesIO(); new.write(raw[:17]); toc = []
    for module,(kind,start,size) in pyz.toc.items():
        data = zlib.compress(marshal.dumps(replacements.pop(module)),6) if module in replacements else raw[start:start+size]
        toc.append((module,(kind,new.tell(),len(data)))); new.write(data)
    for module,code in replacements.items():
        data = zlib.compress(marshal.dumps(code),6); toc.append((module,(0,new.tell(),len(data)))); new.write(data)
    start = new.tell(); new.write(marshal.dumps(toc)); new.seek(8); new.write(struct.pack('!i',start))
    entry = compile('''import sys,os,traceback
try:
    from '''+('openhw_launcher' if args.launcher else 'openhw_updater')+''' import main
    main('''+(repr('Development/Updater/Bundled/manifest.json') if args.bundle else '')+''')
except Exception:
    if '--verify-payload' in sys.argv:
        traceback.print_exc()
        if sys.stderr: sys.stderr.flush()
        os._exit(1)
    raise
''','utility_entry.py','exec')
    blob = io.BytesIO(); toc = []; entry_replaced = False
    for member,(start,size,expanded,compressed,kind) in pkg.toc.items():
        if member == name:
            data = new.getvalue(); expanded = len(data); data = zlib.compress(data,9) if compressed else data
        elif member == 'release_setup' and kind == 's':
            entry_replaced = True
            data = marshal.dumps(entry); expanded = len(data); data = zlib.compress(data,9) if compressed else data
        else: data = engine[pkg._start_offset+start:pkg._start_offset+start+size]
        toc.append((blob.tell(),len(data),expanded,compressed,kind,member)); blob.write(data)
    if not entry_replaced: raise ValueError('Installer entry point was not found')
    toc.extend((0,0,0,0,'o',member) for member in pkg.options)
    start = blob.tell(); table = CArchiveWriter._serialize_toc(toc); blob.write(table)
    cookie = struct.unpack(pkg._COOKIE_FORMAT,engine[pkg._end_offset-pkg._COOKIE_LENGTH:pkg._end_offset])
    blob.write(struct.pack(pkg._COOKIE_FORMAT,cookie[0],blob.tell()+pkg._COOKIE_LENGTH,start,len(table),cookie[4],cookie[5]))
    helper = args.work/('LauncherEngine.exe' if args.launcher else 'UpdaterEngine.exe'); helper.write_bytes(engine[:pkg._start_offset]+blob.getvalue())
    archive = args.work/'updater.zip'
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as out:
        runtime = 'Development/'+('Launcher' if args.launcher else 'Updater')+'/Runtime/'+version+'/'
        out.write(helper,runtime+helper.name)
        if args.bundle:
            for path in args.bundle.rglob('*'):
                if path.is_file():out.write(path,path.relative_to(args.bundle).as_posix())
        for path in sorted(support.rglob('*')):
            if path.is_file():
                out.write(path,runtime+'Development/'+path.relative_to(support).as_posix())
        if ssl_policy and not (support/'codex-rejected-cas.pem').is_file():
            out.write(ssl_policy,runtime+'Development/codex-rejected-cas.pem')
        from PIL import Image
        concept=Image.open(source/'assets/UI/concept_chamber.png').convert('RGB')
        graded=args.work/'diagnostics-concept.png'
        Image.blend(concept,Image.new('RGB',concept.size,'#0b1820'),.77).save(graded)
        out.write(graded,'Development/Launcher/Theme/diagnostics-concept.png')
        # Both utilities provide the same themed update interface.
        theme=source/'assets/Launcher'
        for asset in sorted(theme.iterdir()):
            if asset.is_file() and asset.suffix in ('.png','.ttf','.txt','.json','.ico'):
                if asset.suffix=='.ttf':
                    out.write(asset,'Development/'+('Launcher' if args.launcher else 'Updater')+'/Runtime/'+version+'/Theme/'+asset.name)
                else:
                    out.write(asset,'Development/Launcher/Theme/'+asset.name)
        out.writestr(runtime+'runtime-ready.txt','')
    payload = archive.read_bytes(); bootstrap = args.bootstrap.read_bytes()
    args.output.parent.mkdir(parents=True,exist_ok=True)
    args.output.write_bytes(bootstrap+payload+struct.pack('<16sQQ32s',b'OPENHW1SETUPZIP\0',len(bootstrap),len(payload),hashlib.sha256(payload).digest()))
    receipt = dict(version=version,protocol=4,file=str(args.output),size=args.output.stat().st_size,
        sha256=hashlib.sha256(args.output.read_bytes()).hexdigest(), gameRun=False, liveInstallationUpdated=False)
    (args.work/'build-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
    print(json.dumps(receipt,indent=2))


if __name__ == '__main__': main()
