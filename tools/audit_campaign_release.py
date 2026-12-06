"""Compare campaign presentation inputs with packages and replayed installations."""
import argparse
import hashlib
import json
from pathlib import Path
from zipfile import ZipFile

from openhw_updater import UPDATER_VERSION, compare_versions, retired_mission_sky
from release_content_policy import CATACLYSM_SKY_FILES, CATACLYSM_SKY_ROOT, CATACLYSM_TEST_SKY_FILES
from release_mission_authoring import select_mission_files
from release_sky_lighting import MISSION_LIGHTING_IDS, missing_pairs

TEST_SKY_BASENAMES = {name.lower() for name in CATACLYSM_TEST_SKY_FILES}


def stream_hash(stream):
    digest = hashlib.sha256()
    for block in iter(lambda: stream.read(1024 * 1024), b''):
        digest.update(block)
    return digest.hexdigest()


def package_check(package, expected):
    with ZipFile(package) as archive:
        members = {name.lower(): name for name in archive.namelist()}
        missing, different = [], []
        for name, digest in expected.items():
            member = members.get(name.lower())
            if member is None:
                missing.append(name)
                continue
            with archive.open(member) as stream:
                if stream_hash(stream) != digest:
                    different.append(name)
        return {'verified': len(expected)-len(missing)-len(different),
                'missing': missing, 'different': different,
                'test_sky_files': sorted(name for name in members.values()
                                         if name.rsplit('/',1)[-1].lower() in TEST_SKY_BASENAMES)}


def installed_check(root, expected):
    missing, different = [], []
    for name, digest in expected.items():
        path = root/name
        if not path.is_file():
            missing.append(name)
            continue
        with path.open('rb') as stream:
            if stream_hash(stream) != digest:
                different.append(name)
    return {'verified': len(expected)-len(missing)-len(different),
            'missing': missing, 'different': different,
            'missing_or_invalid_hw1_sky_pairs': missing_pairs(root/'Data/Missions')}

def check_remastered_backgrounds(root):
    backgrounds = root/'RemasteredBackgrounds'
    missing = []
    for mission in MISSION_LIGHTING_IDS:
        for kind, magic in (('sky.dds',b'DDS '),('stars.bin',b'RMS1'),
                            ('scene.bin',b'RMSC3\0\0\0')):
            name = f'mission{mission:02d}_{kind}'
            path = backgrounds/name
            if path.is_file():
                with path.open('rb') as stream:
                    if stream.read(len(magic)) == magic:
                        continue
            missing.append('RemasteredBackgrounds/'+name)
    return missing


def matches_feed(package, row):
    if not row or package.stat().st_size != row.get('size'):
        return False
    with package.open('rb') as stream:
        return stream_hash(stream) == row.get('sha256')


def audit(current, installer, patch, feed, fresh_install=None, updated_installs=()):
    authored = {row['name']:row['sha256'] for row in select_mission_files(current)}
    if not all(f'Mission{mission:02d}.rtxmap' in authored for mission in MISSION_LIGHTING_IDS):
        raise ValueError('The reference installation needs all sixteen authored HW1 maps')
    installed = {'Data/Missions/'+name:digest
                 for name,digest in {**authored, **CATACLYSM_SKY_FILES}.items()}
    setup_members = {'Development/Content/missions/'+name:digest for name,digest in authored.items()}
    setup_members.update({'Development/'+CATACLYSM_SKY_ROOT+'/'+name:digest
                          for name,digest in CATACLYSM_SKY_FILES.items()})
    patch_check = package_check(patch, installed)
    patch_check['not_in_patch'] = patch_check.pop('missing')
    checks = {
        'reference': installed_check(current, {
            'Data/Missions/'+name:digest for name,digest in CATACLYSM_SKY_FILES.items()}),
        'fresh_installer': package_check(installer, setup_members),
        'incremental_patch': patch_check,
    }
    # The update from any supported installation must cover missing owned-data
    # skies, including installations which already reached the current release.
    version = feed['latest']
    incoming = [row for row in feed['patches'] if row['to']==version]
    fresh = feed.get('fresh_install', {})
    updater = feed.get('updater', {})
    checks['update_feed'] = {
        'installer_verified': fresh.get('version')==version and matches_feed(installer, fresh),
        'patch_verified': any(matches_feed(patch,row) for row in incoming),
        'updater_current': compare_versions(updater.get('version','0.0'),UPDATER_VERSION)>=0,
        'repair_supplied': bool(incoming) and all(
            any(action.get('kind')=='repair-mission-skies-v1'
                for action in row.get('post_actions', []))
            for row in incoming)}
    if fresh_install:
        checks['fresh_install_replay'] = installed_check(fresh_install, installed)
        checks['fresh_install_replay']['missing'].extend(check_remastered_backgrounds(fresh_install))
        checks['fresh_install_replay']['test_sky_files'] = [name for name in CATACLYSM_TEST_SKY_FILES
                                                           if (fresh_install/'Data/Missions'/name).exists()]
    else:
        checks['fresh_install_replay'] = {'replay_required': True}
    if updated_installs:
        for root in updated_installs:
            result = installed_check(root, installed)
            transactions = root/'Development/Updater/Transactions'
            result['test_sky_files'] = [name for name, _ in retired_mission_sky(root)]
            for backup in sorted(transactions.glob('*/backup')):
                result['test_sky_files'].extend(
                    backup.relative_to(root).as_posix()+'/'+name for name, _ in retired_mission_sky(backup))
            checks['upgrade_replay/'+root.name] = result
    else:
        checks['upgrade_replay'] = {'replay_required': True}
    failed = any(value for result in checks.values() for name,value in result.items()
                 if name in ('missing','different','test_sky_files','missing_or_invalid_hw1_sky_pairs','replay_required'))
    ok = not failed and all(checks['update_feed'].values())
    return {'version':version, 'passed':ok, 'checks':checks}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('current','installer','patch','feed'):
        parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--updated-install',type=Path,action='append',default=[])
    for name in ('fresh-install','output'):
        parser.add_argument('--'+name,type=Path)
    args = parser.parse_args()
    feed = json.loads(args.feed.read_text(encoding='utf-8-sig'))
    result = audit(args.current,args.installer,args.patch,feed,args.fresh_install,args.updated_install)
    report = json.dumps(result,indent=2)+'\n'
    if args.output:
        args.output.write_text(report,encoding='utf-8')
    print(report,end='')
    return 0 if result['passed'] else 1


if __name__=='__main__':
    raise SystemExit(main())
