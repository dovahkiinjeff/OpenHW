"""Prepare an uninstalled, relocatable release from reviewed source inputs."""
import argparse,hashlib,json,re,shutil,zipfile
from pathlib import Path

def sha(path):
    with Path(path).open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def defaults(text):
    from release_identity_policy import remove_private_identity
    text=remove_private_identity(text)
    # A preset config exists on first launch, so request display detection
    # explicitly. No developer machine paths or graphics-adapter IDs survive.
    omitted={'homeworlddatapath','screenwidth','screenheight','screendepth','refreshrate',
             'devicecrc','deviceindex','playerpassword','detectdisplayonfirstboot'}
    lines=[line for line in text.splitlines() if not line.split() or line.split()[0].lower() not in omitted]
    return '\n'.join(lines).rstrip()+'\n\ndetectDisplayOnFirstBoot    1\n'

def stage(repo, profile, destination, normal_build=None, diagnostic_build=None, tools_dir=None,
          version=None, launcher=None, updater=None):
    from release_content_policy import RUNTIME_SUPPLIED, require_cataclysm_sky, verify_profile
    repo,profile,destination=map(lambda p:Path(p).resolve(),(repo,profile,destination))
    if version is None:version=json.loads((repo/'updates/stable.json').read_text())['latest']
    from openhw_updater import version_key
    version_key(version)
    inventory=verify_profile(profile)
    require_cataclysm_sky(inventory)
    if not launcher or not updater:raise ValueError('Fresh releases require explicit Launcher.exe and Updater.exe inputs')
    launcher,updater=Path(launcher).resolve(strict=True),Path(updater).resolve(strict=True)
    if destination.exists() and any(destination.iterdir()):raise ValueError('Release staging directory must be empty')
    if destination==profile or destination.is_relative_to(profile):raise ValueError('Never stage inside release input')
    build=repo/'out/build'
    normal=Path(normal_build) if normal_build else build/'release-no-diagnostics/Release'
    diag=Path(diagnostic_build) if diagnostic_build else build/'deploy-x64-clean/Release'
    imports=Path(tools_dir) if tools_dir else repo/'out/import-tools'
    converter=normal/'ship_texture_dds.exe'
    if not converter.is_file() or 'materialmips'.encode('utf-16le') not in converter.read_bytes():
        raise ValueError('Build ship_texture_dds with material mip preparation for this release')
    destination.mkdir(parents=True,exist_ok=True);dev=destination/'Development';dev.mkdir()
    for category in ('Content','Authored'):
        for row in inventory['files']:
            if not row['path'].startswith(category+'/'):continue
            target=dev/row['path'];target.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(profile/row['path'],target)
    shutil.copyfile(profile/'content-inventory.json',dev/'content-inventory.json')
    shutil.copyfile(profile/'event-edits.json',dev/'event-edits.json')
    shutil.copyfile(profile/'mission-authoring.json',dev/'mission-authoring.json')
    runtime=dev/'Runtime';runtime.mkdir()
    shutil.copyfile(normal/'HomeworldModern.exe',runtime/'OpenHW.exe')
    shutil.copyfile(diag/'HomeworldModern.exe',runtime/'OpenHW-Daignostics.exe')
    editor = Path('Data/Workshop/OpenHWHodEditor.dll')
    (runtime/editor.parent).mkdir(parents=True,exist_ok=True)
    shutil.copyfile(normal/editor,runtime/editor)
    shutil.copyfile(launcher,runtime/'Launcher.exe')
    shutil.copyfile(updater,runtime/'Updater.exe')
    libraries=('SDL2.dll','avcodec-63.dll','avformat-63.dll','avutil-61.dll','swscale-10.dll',
       'DirectXTex.dll','libxess.dll','nvngx_dlss.dll','nvngx_dlssd.dll','nvngx_dlssg.dll',
       'sl.common.dll','sl.interposer.dll','sl.dlss.dll','sl.dlss_d.dll','sl.dlss_g.dll','sl.reflex.dll','sl.pcl.dll',
       'amd_fidelityfx_loader_dx12.dll','amd_fidelityfx_upscaler_dx12.dll','amd_fidelityfx_framegeneration_dx12.dll',
       'amd_fidelityfx_loader_vk.dll','amd_fidelityfx_upscaler_vk.dll','amd_fidelityfx_framegeneration_vk.dll')
    for name in libraries:shutil.copyfile(diag/name,runtime/name)
    for relative in ('Development/ShaderCompiler', 'Licenses/NativeVulkan'):
        if not (normal/relative).is_dir() or not (diag/relative).is_dir():
            raise ValueError('Both builds must include native Vulkan support: '+relative)
        for path in (normal/relative).rglob('*'):
            if path.is_file() and (not (diag/path.relative_to(normal)).is_file() or sha(path)!=sha(diag/path.relative_to(normal))):
                raise ValueError('Native Vulkan support differs between launch modes: '+str(path.relative_to(normal)))
        shutil.copytree(normal/relative, runtime/relative, dirs_exist_ok=True)
    agility_files = ('D3D12/D3D12Core.dll', 'D3D12/LICENSE.txt')
    if any((build_dir / name).exists() for build_dir in (normal, diag) for name in agility_files):
        for name in agility_files:
            normal_agility, diagnostic_agility = normal / name, diag / name
            if (not normal_agility.is_file() or not diagnostic_agility.is_file() or
                    sha(normal_agility) != sha(diagnostic_agility)):
                raise ValueError('Normal and diagnostics builds require matching Agility files: ' + name)
            target = runtime / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(normal_agility, target)
    for name in ('msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll'):
        shutil.copyfile(imports/name,runtime/name)
    (runtime/'Data/UI').mkdir(parents=True,exist_ok=True)
    for name in RUNTIME_SUPPLIED:
        shutil.copyfile(repo/'assets/UI'/Path(name).name, runtime/name)
    (runtime/'Homeworld.cfg').write_text(defaults((profile/'defaults.cfg').read_text()))
    for path in (profile/'Presets').glob('*.cfg'):shutil.copyfile(path,runtime/path.name)
    (runtime/'openhw.portable').write_text('OpenHW '+version+' portable installation\n')
    (runtime/'mods').mkdir();(runtime/'mods/load-order.txt').write_text('# Enabled mods, one per line; no custom mods enabled by default.\n')
    shutil.copytree(profile/'Licenses',runtime/'Licenses',dirs_exist_ok=True)
    shutil.copyfile(repo/'tools/hod-editor/LICENSE',runtime/'Licenses/HODEditorJS-LICENSE.txt')
    shutil.copyfile(repo/'src/ThirdParty/ThreeGoodGodRays/LICENSE',runtime/'Licenses/ThreeGoodGodRays-LICENSE.txt')
    shutil.copytree(repo/'docs/contributor-notices',runtime/'Licenses/ThirdParty',dirs_exist_ok=True)
    shutil.copyfile(repo/'docs/contributors.json',runtime/'Licenses/Contributors.json')
    shutil.copyfile(repo/'LICENSE.txt',runtime/'LICENSE.txt')
    shutil.copyfile(repo/'THIRD_PARTY_NOTICES.md',runtime/'THIRD_PARTY_NOTICES.md')
    (runtime/'version.json').write_text(json.dumps({'version':version,'normal':sha(runtime/'OpenHW.exe'),'diagnostic':sha(runtime/'OpenHW-Daignostics.exe')},indent=2))
    with zipfile.ZipFile(dev/'runtime.zip','w',zipfile.ZIP_DEFLATED,compresslevel=6) as archive:
        for path in sorted(runtime.rglob('*')):
            if path.is_file():archive.write(path,path.relative_to(runtime).as_posix())
    if runtime.resolve().parent!=dev.resolve() or runtime.name!='Runtime':raise ValueError('Unsafe staging cleanup')
    shutil.rmtree(runtime)
    tools=dev/'SetupTools';tools.mkdir()
    for name in ('bc6h_encode.exe','DirectXTex.dll','msvcp140.dll','vcruntime140.dll','vcruntime140_1.dll'):
        shutil.copyfile(imports/name,tools/name)
    shutil.copyfile(converter,tools/converter.name)
    for name in ('remastered_asset_reader.dll','OpenHWAssetCheck.exe'):shutil.copyfile(diag/name,tools/name)
    from openhw_ship_definitions import reviewed_bindings
    (tools/'native-bindings.json').write_text(json.dumps(reviewed_bindings(repo/'src/Game/NativeVisualEvents.c'),indent=2))
    symbols=dev/'Symbols';symbols.mkdir()
    shutil.copyfile(normal/'HomeworldModern.pdb',symbols/'OpenHW.pdb')
    shutil.copyfile(diag/'HomeworldModern.pdb',symbols/'OpenHW-Daignostics.pdb')
    records=[{'path':path.relative_to(destination).as_posix(),'size':path.stat().st_size,'sha256':sha(path)}
             for path in sorted(dev.rglob('*')) if path.is_file()]
    manifest={'schema':1,'version':version,'install_location':'installer-directory','sky_size':1024,
      'executables':['OpenHW.exe','OpenHW-Daignostics.exe'],'diagnostic_directory':'Development','files':records,
      'content_policy':2,'content_inventory':'Development/content-inventory.json',
      'excluded_mods':['Custom_Kushan_Assault_Frigate'],
      'settings':'Reviewed presets; display dimensions/refresh/adapter IDs detected on first boot'}
    (dev/'release.json').write_text(json.dumps(manifest,indent=2))
    (destination/'READ ME.txt').write_text('OpenHW '+version+'\n\nPut OpenHW-Setup.exe in a new writable game folder and select your Homeworld Remastered Collection folder.\n'
      'Installation stays beside this installer, including saves, settings, imports and caches.\n'
      'Run OpenHW.exe for no logging, or OpenHW-Daignostics.exe for full logging in Development.\n'
      'Launcher.exe and Updater.exe are included. No earlier OpenHW patches are required.\n'
      'Resolution and refresh rate detect on first boot. Setup does not launch the game.\n'
      'Retail data is imported locally. Approved concept art and upscaled Classic textures are inventoried separately.\n')
    print('Release staged:',len(records),'files;',sum(r['size'] for r in records),'bytes')
    return manifest

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('repo','profile','output'):p.add_argument('--'+key,type=Path,required=True)
    for key in ('normal-build','diagnostic-build','tools-dir'):p.add_argument('--'+key,type=Path)
    p.add_argument('--version',help='Game release; defaults to the current stable feed version')
    for key in ('launcher','updater'):p.add_argument('--'+key,type=Path,required=True)
    a=p.parse_args();stage(a.repo,a.profile,a.output,a.normal_build,a.diagnostic_build,a.tools_dir,a.version,a.launcher,a.updater)
