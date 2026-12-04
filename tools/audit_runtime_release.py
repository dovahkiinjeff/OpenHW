"""Compare the reference game and clean replay, including both archive indexes."""
import argparse
from collections import Counter
import json
from pathlib import Path
import zlib

from openhw_obig import validate
from release_content_policy import digest


LOCAL_DIRECTORIES = {
    'backups', 'development', 'modding', 'mods', 'rtxexports', 'rtxlighting',
    'savedgames', 'screenshots',
}
GAME_ARCHIVE = 'OpenHW-HW1.obig'
RUNTIME_DEVELOPMENT_FILES = (
    'Development/PreparedMaterialMips.bin',
    'Development/SetupTools/ship_texture_dds.exe',
)


def loose_inventory(root):
    files = {}
    for entry in root.iterdir():
        if entry.name.lower() in LOCAL_DIRECTORIES:
            continue
        for path in entry.rglob('*') if entry.is_dir() else (entry,):
            if path.is_file() and path.name.lower() != GAME_ARCHIVE.lower():
                files[path.relative_to(root).as_posix().lower()] = path
    for name in RUNTIME_DEVELOPMENT_FILES:
        path = root/name
        if path.is_file():
            files[name.lower()] = path
    return files


def matches_archive(path, record):
    _, size, crc = record
    if path.stat().st_size != size:
        return False
    with path.open('rb') as stream:
        actual = 0
        for block in iter(lambda: stream.read(1024*1024), b''):
            actual = zlib.crc32(block,actual)
    return actual == crc


def compare(reference, replay):
    # Offsets can differ when the same content is produced by a different
    # conversion recipe. The stored size and CRC cover each member's data.
    old_index = validate(reference/GAME_ARCHIVE)
    new_index = validate(replay/GAME_ARCHIVE)
    baseline = loose_inventory(reference)
    staged = loose_inventory(replay)
    loose = {}
    for name, source in sorted(baseline.items()):
        target = staged.get(name)
        if target:
            loose[name] = ('identical' if source.stat().st_size==target.stat().st_size
                           and digest(source)==digest(target) else 'different')
        else:
            packed = new_index.get(name) or new_index.get(name.removeprefix('data/'))
            if packed is None:
                loose[name] = 'absent'
            else:
                loose[name] = ('matches archive member' if matches_archive(source,packed)
                               else 'differs from archive member')
    archived = {}
    for name, prior in old_index.items():
        output = new_index.get(name)
        if output is None:
            target = staged.get(name) or staged.get('data/'+name)
            if target is None:
                archived[name] = 'absent'
            else:
                archived[name] = ('matches loose runtime file' if matches_archive(target,prior)
                                  else 'changed loose runtime file')
        elif output[1:] != prior[1:]:
            override = baseline.get(name) or baseline.get('data/'+name)
            archived[name] = ('matches reference loose file' if override and matches_archive(override,output)
                              else 'different')
    return {
        'loose_files': {'counts':dict(Counter(loose.values())), 'files':loose},
        'archive': {'reference_members':len(old_index), 'replay_members':len(new_index),
                    'counts':dict(Counter(archived.values())), 'differences':archived},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('reference','replay','output'):
        parser.add_argument('--'+name,type=Path,required=True)
    args = parser.parse_args()
    report = compare(args.reference,args.replay)
    args.output.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    for group in ('loose_files','archive'):
        print(group, json.dumps(report[group]['counts']))


if __name__ == '__main__':
    main()
