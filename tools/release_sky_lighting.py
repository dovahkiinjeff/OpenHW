"""Restore mission lighting skies from the user's Classic archive, preserving authoring."""
from math import isfinite
from pathlib import Path
import json,os,shutil,struct,subprocess
from tempfile import TemporaryDirectory

MISSION_LIGHTING_IDS = range(1, 17)

def valid_pair(root,mission):
    stem=f'mission{mission:02d}_sky'
    try:
        sky = root/(stem+'.dds')
        with sky.open('rb') as f:header=f.read(148)
        text=(root/(stem+'.hdrmeta')).read_text(encoding='ascii').split()
        return (len(header)==148 and header[:4]==b'DDS '
                and struct.unpack_from('<II',header,12)==(2048,4096)
                and struct.unpack_from('<I',header,28)[0]==1 and header[84:88]==b'DX10'
                and struct.unpack_from('<I',header,128)[0]==95
                and sky.stat().st_size==148+(4096//4)*(2048//4)*16
                and len(text)==16 and text[0]=='HWSKYHDR1'
                and text[1] in ('0','1') and all(isfinite(float(value)) for value in text[2:13])
                and all(value.isdecimal() for value in text[13:]))
    except (OSError,ValueError,struct.error):return False

def missing_pairs(destination, existing=None):
    return tuple(mission for mission in MISSION_LIGHTING_IDS
                 if not valid_pair(destination,mission)
                 and (existing is None or not valid_pair(existing,mission)))

def copy_mission03(destination, existing):
    source = destination if valid_pair(destination,1) else existing
    destination.mkdir(parents=True,exist_ok=True)
    for suffix in ('.dds','.hdrmeta'):
        target = destination/('mission03_sky'+suffix)
        pending = target.with_suffix(target.suffix+'.pending')
        shutil.copyfile(source/('mission01_sky'+suffix),pending)
        pending.replace(target)

def ensure(root,classic=None,selected=None,existing=None):
    root=Path(root).resolve();destination=root/'Data/Missions'
    missing = missing_pairs(destination,existing)
    if not missing:return 0
    if missing == (3,):
        copy_mission03(destination,existing)
        if not valid_pair(destination,3):raise ValueError('Mission 03 lighting copy is incomplete')
        return 1
    if classic is None:
        if selected is not None:
            from portable_setup import collection_paths
            _,classic_dir=collection_paths(selected);classic=classic_dir/'Homeworld.big'
        else:
            for name in ('build-source-receipt.json','SetupSources/source-receipt.json'):
                receipt=root/'Development'/name
                if not receipt.is_file():continue
                data=json.loads(receipt.read_text())
                if data.get('schema')==2:classic=Path(data['classic'])/'Homeworld.big'
                elif (root/'Development/SetupSources/Classic/Homeworld.big').is_file():classic=root/'Development/SetupSources/Classic/Homeworld.big'
                if classic is not None and Path(classic).is_file():break
    if classic is None or not Path(classic).is_file():raise ValueError('Select the original Homeworld Collection to repair mission lighting.')
    scratch=root/'Development/Temp';scratch.mkdir(parents=True,exist_ok=True)
    with TemporaryDirectory(prefix='mission-lighting-',dir=scratch) as folder:
        created = generate(root,Path(classic).resolve(),destination,Path(folder),missing,existing)
    if missing_pairs(destination,existing):raise ValueError('Mission lighting repair incomplete')
    print('All 16 mission lighting skies are ready.',flush=True)
    return created

def generate(root,classic,destination,work,missing,existing):
    btg_dir=work/'btg';btg_dir.mkdir(exist_ok=True)
    from extract_vanilla_ship_textures import read_archive,entry_bytes
    from generate_mission_skies import (MISSION_BTG,UNIQUE_ASSET_MISSIONS,parse_btg,render_btg,add_star,enforce_spherical_edges,analyze_sky,reproject_dual_paraboloid,write_hwfloat,write_metadata)
    from PIL import Image
    names={n+'.btg' for n in MISSION_BTG.values()};found=set()
    for archive in (classic,classic.with_name('Update.big')):
        if not archive.is_file():continue
        blob,entries=read_archive(archive)
        for entry in entries:
            name=entry.name.replace('\\','/').split('/')[-1].lower()
            if name in names:(btg_dir/name).write_bytes(entry_bytes(blob,entry));found.add(name)
        del blob,entries
    if found!=names:raise ValueError('Missing Classic sky sources: '+', '.join(sorted(names-found)))
    material=Image.open(Path(__file__).parent/'sky_materials/btg_microstructure.png').convert('L')
    encoder=root/'Development/SetupTools/bc6h_encode.exe'
    if not encoder.is_file():raise ValueError('Installed sky converter is missing')
    destination.mkdir(parents=True,exist_ok=True);created=0
    for mission in UNIQUE_ASSET_MISSIONS:
        if mission not in missing:continue
        print(f'Restoring mission {mission:02d} lighting sky...',flush=True)
        btg=parse_btg(btg_dir/(MISSION_BTG[mission]+'.btg'))
        background=render_btg(btg,4096,2048,material,mission);metadata_image=background.copy()
        for star in btg['stars']:add_star(metadata_image,star,btg['header']['page_width'],btg['header']['page_height'])
        enforce_spherical_edges(metadata_image);metadata=analyze_sky(metadata_image,mission);del metadata_image
        image=reproject_dual_paraboloid(background);del background
        raw=work/'current.hwf6';write_hwfloat(raw,image);del image
        stem=f'mission{mission:02d}_sky';dds=work/(stem+'.dds');meta=work/(stem+'.hdrmeta')
        subprocess.run([str(encoder),str(raw),str(dds)],cwd=root,check=True);write_metadata(meta,metadata)
        os.replace(dds,destination/dds.name);os.replace(meta,destination/meta.name);raw.unlink();created+=1
    if 3 in missing:
        copy_mission03(destination,existing)
        created+=1
    return created
