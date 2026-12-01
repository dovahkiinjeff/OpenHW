"""Stage supplemental Somtaaw normal and specular maps from installed art."""
import argparse
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageFilter

from import_remastered_interceptor import dds_rgba


STRIKECRAFT = ('sAcolyte', 'sACV', 'sRecon')
COMMAND_SHIP = (
    'sMothership', 'sMothershipArmour', 'sMothershipDockingBay',
    'sMothershipLowerSpine', 'sMothershipMicro', 'sMothershipOreCanArmour',
    'sMothershipSpecial', 'sMothershipWeapons',
)
SOMTAAW_HULLS = (*STRIKECRAFT, 'sWorker', *COMMAND_SHIP)


def page(package, stem, size=None):
    path = package / f'{stem}.dds'
    with path.open('rb') as stream:
        header = stream.read(128)
        # The local HOD importer writes tightly packed RGBA8. Read its rows
        # directly, and use Pillow for any other DDS layout.
        if (len(header) == 128 and header[:4] == b'DDS ' and
                struct.unpack_from('<8I', header, 76) ==
                (32, 0x41, 0, 32, 0xff, 0xff00, 0xff0000, 0xff000000)):
            height, width, pitch = struct.unpack_from('<III', header, 12)
        else:
            height = width = pitch = 0
        if width and height and pitch == width * 4:
            image = Image.frombytes('RGBA', (width, height), stream.read(width * height * 4))
        else:
            stream.seek(0)
            with Image.open(stream) as source:
                image = source.convert('RGBA')
    if size is not None and image.size != size:
        raise ValueError(f'Texture size mismatch: {path}')
    return image


def unorm(channel):
    return np.asarray(channel, dtype=np.float32) / 255.0


def texture(channels):
    rgba = np.stack(channels, axis=-1)
    return dds_rgba(Image.fromarray(np.uint8(np.rint(np.clip(rgba, 0, 1) * 255))))


def normal_page(luminance, paint_edges, emission, stronger=False):
    # Isolate panel-scale contrast. Suppress paint boundaries and lamps so
    # changing the fleet colors or switching on the engines adds no relief.
    scale = max(luminance.size) / 2048.0
    fine = unorm(luminance.filter(ImageFilter.GaussianBlur(max(0.5, scale))))
    broad = unorm(luminance.filter(ImageFilter.GaussianBlur(max(2.0, 12 * scale))))
    detail = fine - broad
    gain, max_slope = 4.5, 0.40
    if stronger:
        # Keep panel relief visible after mip filtering by adding a wider
        # detail band. Bound the resulting slopes to about 38 degrees.
        panel = unorm(luminance.filter(ImageFilter.GaussianBlur(max(1.25, 3 * scale))))
        shading = unorm(luminance.filter(ImageFilter.GaussianBlur(max(5.0, 27 * scale))))
        detail += 1.8 * (panel - shading)
        gain, max_slope = 10.0, 0.78
    dy, dx = np.gradient(detail)
    strength = gain * (1.0 - paint_edges) * (1.0 - emission)
    x = -dx * strength
    y = -dy * strength
    length = np.hypot(x, y)
    limit = max_slope / np.maximum(length, max_slope)
    x *= limit
    y *= limit
    z = 1.0 / np.sqrt(1.0 + x*x + y*y)
    return texture((0.5 + 0.5*x*z, 0.5 + 0.5*y*z, 0.5 + 0.5*z, np.ones_like(z)))


def material_page(luminance, paint, emission, authored_roughness=None):
    # Painted panels are rougher, and emissive surfaces reflect less. Alpha
    # uses the native ship shader's [129, 253] environment-mask range.
    coverage = np.clip(3.0 * unorm(luminance), 0, 1) * (1.0 - 0.85 * emission)
    sharpness = (0.30 - 0.16*paint) * coverage
    roughness = (0.41 + 0.18*paint + 0.08*emission
                 if authored_roughness is None else unorm(authored_roughness))
    specular = (0.26 - 0.12*paint) * coverage
    environment = (129.0 + 124.0*0.8*specular) / 255.0
    return texture((sharpness, roughness, specular, environment))


def stage_ship(package, output, ship, stronger=False):
    output.mkdir(parents=True, exist_ok=True)
    if stronger:
        definition = (package / 'ship.owshipdef').read_text(encoding='utf-8-sig')
        stems = tuple(dict.fromkeys(line.split()[3] for line in definition.splitlines()
                                    if line.startswith('surface ')))
        if not stems:
            raise ValueError(f'No surface pages in {package / "ship.owshipdef"}')
    else:
        stems = ('c0_m0',) if ship == 'sRecon' else ('c0_m0', 'c0_m1', 'c0_m2')
    for stem in stems:
        diffuse = page(package, stem)
        luminance = diffuse.convert('L')
        paint_masks = [page(package, f'{stem}_teamEffect{index}', diffuse.size).getchannel('R')
                       for index in (0, 1)]
        paint = 1.0 - (1.0 - unorm(paint_masks[0])) * (1.0 - unorm(paint_masks[1]))
        edges = [ImageChops.subtract(mask.filter(ImageFilter.MaxFilter(5)),
                                    mask.filter(ImageFilter.MinFilter(5)))
                 for mask in paint_masks]
        paint_edges = np.clip(3.0 * unorm(ImageChops.lighter(*edges)), 0, 1)

        engine_on = f'{stem}_engineOn'
        has_engine_on = (package / f'{engine_on}.lif').is_file() if stronger else stem == 'c0_m1'
        variants = (stem, engine_on) if has_engine_on else (stem,)
        emissions = {variant: page(package, f'{variant}_emissive', diffuse.size).convert('L')
                     for variant in variants}
        protected = emissions[stem]
        for variant in variants[1:]:
            protected = ImageChops.lighter(protected, emissions[variant])
        emission = np.clip(5.0 * unorm(protected.filter(ImageFilter.MaxFilter(3))), 0, 1)
        normal = normal_page(luminance, paint_edges, emission, stronger)
        legacy_normal = None

        for variant in variants:
            normal_name = f'{variant}_normal.dds'
            existing = package / normal_name
            if existing.is_file():
                existing_normal = existing.read_bytes()
                if existing_normal != normal:
                    if stronger and legacy_normal is None:
                        legacy_normal = normal_page(luminance, paint_edges, emission)
                    if existing_normal != legacy_normal:
                        if stronger:
                            print(f'Preserving existing normal: {existing}', flush=True)
                            continue
                        raise ValueError(f'Existing normal map would be overwritten: {existing}')
            (output / normal_name).write_bytes(normal)
            material_name = f'{variant}_material.dds'
            if not stronger and stem == 'c0_m2':
                continue  # This page already has authored reflection masks.
            current = page(package, f'{variant}_material', diffuse.size)
            extrema = current.getextrema()
            has_specular = extrema[0] != (0, 0) or extrema[2] != (0, 0) or extrema[3] != (129, 129)
            if stronger and has_specular:
                continue
            roughness = current.getchannel('G') if stronger or ship == 'sRecon' else None
            material = material_page(luminance, paint, np.clip(5.0 * unorm(emissions[variant]), 0, 1), roughness)
            if has_specular:
                if (package / material_name).read_bytes() != material:
                    raise ValueError(f'Existing reflection masks would be overwritten: {package / material_name}')
            (output / material_name).write_bytes(material)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True, help='Existing game installation')
    parser.add_argument('--output', type=Path, required=True, help='New staging directory')
    parser.add_argument('--ship', action='append', choices=SOMTAAW_HULLS,
                        help='Limit staging to the named ship or command-ship component.')
    parser.add_argument('--stronger', action='store_true',
                        help='Stage stronger panel relief for all five hulls and command-ship components.')
    args = parser.parse_args()
    if not args.stronger and args.ship and any(ship not in STRIKECRAFT for ship in args.ship):
        parser.error('Command-ship and Worker packages require --stronger')
    args.output.mkdir(parents=True)
    for ship in args.ship or (SOMTAAW_HULLS if args.stronger else STRIKECRAFT[:2]):
        relative = Path('r1') / ship / 'RMNative'
        stage_ship(args.root / relative, args.output / relative, ship, args.stronger)
        print(f'Staged material sidecars: {relative}', flush=True)
