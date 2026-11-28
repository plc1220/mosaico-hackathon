"""Assemble a simulator-only Mosaico UF2 from a normal application build."""

import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


PROJECT = Path(__file__).resolve().parents[1]
BUILD = PROJECT / 'build'
BASE = PROJECT.parents[1] / 'submodule/esp-mosaico-utils/firmware/recovery'


def prepare() -> Path:
    idf = Path(os.environ['IDF_PATH'])
    sys.path.insert(0, str(idf / 'components/partition_table'))
    from gen_esp32part import PartitionTable

    flasher = json.loads((BUILD / 'flasher_args.json').read_text())
    if flasher['extra_esptool_args']['chip'] != 'esp32s31':
        raise ValueError('Build the esp32s31 target before preparing a Wokwi image.')

    table_image = BUILD / flasher['partition-table']['file']
    table = PartitionTable.from_binary(table_image.read_bytes())
    images = [(int(flasher['partition-table']['offset'], 0), table_image)]
    base_images = json.loads((BASE / 'manifest.json').read_text())['images']
    for name in ('bootloader', 'recovery'):
        record = base_images[name]
        path = BASE / record['file']
        if hashlib.sha256(path.read_bytes()).hexdigest() != record['sha256']:
            raise ValueError(f'Published {name} image does not match the toolkit manifest.')
        images.append((int(record['offset'], 0), path))

    # Erased virtual otadata lets the retained bootloader select main_app.
    # Its separate recovery installer contains a one-shot maintenance marker.
    app_images = [
        ('main_app', BUILD / flasher['app']['file']),
        ('emote_gen', BUILD / 'emote_gen.bin'),
        ('ui_apps', BUILD / 'ui_apps.bin'),
    ]
    for label, image in app_images:
        partition = table.find_by_name(label)
        if partition is None or image.stat().st_size > partition.size:
            raise ValueError(f'{image.name} does not fit the compiled {label} partition.')
        images.append((partition.offset, image))

    destination = BUILD / 'wokwi-preview.uf2'
    with tempfile.TemporaryDirectory(dir=BUILD) as temp:
        result = Path(temp) / destination.name
        command = [sys.executable, '-m', 'esptool', '--chip', 'esp32s31',
                   'merge-bin', '--format', 'uf2', '-o', str(result)]
        for offset, path in sorted(images):
            command.extend([hex(offset), str(path)])
        subprocess.run(command, check=True)
        result.replace(destination)
    return destination


if __name__ == '__main__':
    if not os.environ.get('IDF_PATH'):
        sys.exit('Activate the pinned ESP-IDF environment first.')
    try:
        print(prepare())
    except (KeyError, OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f'Could not prepare the Wokwi image: {error}')
