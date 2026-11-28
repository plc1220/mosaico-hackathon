"""Publish Lumo OS activities and build their portable device catalog."""

import argparse
from contextlib import contextmanager
import json
import os
from pathlib import Path
import re
import struct
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CATALOG = ROOT / 'catalog/packages'
MAX_APPS = 8
MAX_PAGES = 8
MAX_JSON = 64 * 1024
ID = re.compile(r'[a-z][a-z0-9]*(?:-[a-z0-9]+)*', re.ASCII)
VERSION = re.compile(r'(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)\.(?:0|[1-9][0-9]*)', re.ASCII)
TEXT = re.compile(r"[a-zA-Z0-9 .,!?'()/\-:]+", re.ASCII)
APP = struct.Struct('<25s16s25s25s57sB')
PAGE = struct.Struct('<25s35s35s35sB19sB19sB')


def unique_fields(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f'duplicate JSON field {key!r}')
        result[key] = value
    return result


def fields(value, names, where):
    if not isinstance(value, dict) or set(value) != set(names.split()):
        raise ValueError(f'{where} must have exactly these fields: {names}')


def array(value, minimum, maximum, where):
    if not isinstance(value, list) or not minimum <= len(value) <= maximum:
        raise ValueError(f'{where} must be an array of {minimum} to {maximum} items')
    return value


def string(value, size, where, pattern=TEXT):
    if not isinstance(value, str) or not 1 <= len(value) <= size or value != value.strip() or not pattern.fullmatch(value):
        raise ValueError(f'{where}: expected 1 to {size} supported ASCII characters with no surrounding spaces')
    return value.encode('ascii')


def encode(package):
    fields(package, 'id version title author description pages', 'package')
    pages = array(package['pages'], 1, MAX_PAGES, 'pages')
    parts = [APP.pack(string(package['id'], 24, 'id', ID), string(package['version'], 15, 'version (major.minor.patch)', VERSION),
                      string(package['title'], 24, 'title'), string(package['author'], 24, 'author'),
                      string(package['description'], 56, 'description'), len(pages))]
    page_numbers = {}
    for index, page in enumerate(pages):
        fields(page, 'id title lines actions', f'page {index + 1}')
        page_id = page['id']
        string(page_id, 24, f'page {index + 1} id', ID)
        if page_id in page_numbers:
            raise ValueError(f'duplicate page ID {page_id!r}')
        page_numbers[page_id] = index

    for index, page in enumerate(pages):
        where = f"page {page['id']!r}"
        title = string(page['title'], 24, f'{where} title')
        lines = [string(line, 34, f'{where} line') for line in array(page['lines'], 2, 3, f'{where} lines')]
        if len(lines) == 2:
            lines.append(b'')
        actions = array(page['actions'], 0, 2, f'{where} actions')
        slots = []
        for action in actions:
            fields(action, 'label target', f'{where} action')
            label = string(action['label'], 18, f'{where} action label')
            target = action['target']
            if target == '@exit':
                position = 255
            elif target == '@next' and index + 1 < len(pages):
                position = index + 1
            elif isinstance(target, str) and target in page_numbers:
                position = page_numbers[target]
            else:
                raise ValueError(f'{where}: unknown or out-of-range action target {target!r}')
            slots.extend([label, position])
        slots.extend([b'', 0] * (2 - len(actions)))
        parts.append(PAGE.pack(title, *lines, len(actions), *slots))
    return b''.join(parts)


def take_string(raw):
    head, separator, tail = raw.partition(b'\0')
    if not separator or any(tail):
        raise ValueError('catalog string needs a zero terminator and zero padding')
    return head.decode('ascii')


def validate_pack(data: bytes) -> None:
    """Check a runtime catalog or installed snapshot before transferring it."""
    max_bytes = 8 + MAX_APPS * (APP.size + MAX_PAGES * PAGE.size)
    if not 8 <= len(data) <= max_bytes or data[:5] != b'LXPK\x01' or data[6:8] != b'\0\0':
        raise ValueError('invalid LXPK v1 header or length')
    app_count = data[5]
    if app_count > MAX_APPS:
        raise ValueError('too many packages in LXPK catalog')
    cursor = 8
    seen = set()
    for _ in range(app_count):
        if cursor + APP.size > len(data):
            raise ValueError('truncated package in LXPK catalog')
        app_id, version, title, author, description, count = APP.unpack_from(data, cursor)
        cursor += APP.size
        if not 1 <= count <= MAX_PAGES or cursor + count * PAGE.size > len(data):
            raise ValueError('invalid page count or truncated LXPK pages')
        package = {'id': take_string(app_id), 'version': take_string(version), 'title': take_string(title),
                   'author': take_string(author), 'description': take_string(description), 'pages': []}
        if package['id'] in seen:
            raise ValueError(f"duplicate package ID {package['id']!r} in LXPK catalog")
        seen.add(package['id'])
        for page_number in range(count):
            heading, first, second, third, action_count, a, x, b, y = PAGE.unpack_from(data, cursor)
            cursor += PAGE.size
            if action_count > 2:
                raise ValueError('invalid action count in LXPK page')
            lines = [take_string(first), take_string(second)]
            last = take_string(third)
            if last:
                lines.append(last)
            actions = []
            for i, (label, target) in enumerate(((a, x), (b, y))):
                label = take_string(label)
                if i < action_count:
                    actions.append({'label': label, 'target': '@exit' if target == 255 else f'p{target}'})
                elif label or target:
                    raise ValueError('nonzero unused action slot in LXPK page')
            package['pages'].append({'id': f'p{page_number}', 'title': take_string(heading), 'lines': lines, 'actions': actions})
        encode(package)
    if cursor != len(data):
        raise ValueError('unexpected trailing bytes in LXPK catalog')


def parse_package(raw):
    if len(raw) > MAX_JSON:
        raise ValueError('package JSON exceeds 64 KiB')
    try:
        package = json.loads(raw.decode('utf-8'), object_pairs_hook=unique_fields)
    except RecursionError as error:
        raise ValueError('package JSON is too deeply nested') from error
    return package, encode(package)


def read_package(path):
    try:
        with path.open('rb') as source:
            return parse_package(source.read(MAX_JSON + 1))
    except ValueError as error:
        raise ValueError(f'{path}: {error}') from error


def read_catalog(directory):
    if not directory.is_dir():
        raise ValueError(f'Catalog directory does not exist: {directory}')
    result = {}
    for path in sorted(directory.glob('*.json')):
        metadata, encoded = read_package(path)
        app_id = metadata['id']
        if app_id in result:
            raise ValueError(f'duplicate package ID {app_id!r} in {directory}')
        if path.name != f'{app_id}.json':
            raise ValueError(f'{path}: expected filename {app_id}.json')
        result[app_id] = (metadata, encoded)
    if len(result) > MAX_APPS:
        raise ValueError(f'a catalog fits at most {MAX_APPS} packages')
    return result


def write_atomic(path, data):
    if path.is_file() and path.read_bytes() == data:
        return
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as file:
        temp = Path(file.name)
        try:
            file.write(data)
            file.flush()
            os.fsync(file.fileno())
        except BaseException:
            temp.unlink(missing_ok=True)
            raise
    try:
        temp.replace(path)
    finally:
        temp.unlink(missing_ok=True)


@contextmanager
def publication_lock(directory):
    # The catalog is published from the Mac. A directory lock survives neither a crash nor logout.
    import fcntl
    fd = os.open(directory, os.O_RDONLY)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX)
        yield
    finally:
        os.close(fd)


def pack_apps(apps):
    return b'LXPK' + bytes([1, len(apps), 0, 0]) + b''.join(apps[key][1] for key in sorted(apps))


def publish(directory, submission, preview=None):
    package, encoded = submission
    app_id = package['id']
    destination = directory / f'{app_id}.json'
    with publication_lock(directory):
        apps = read_catalog(directory)
        previous = apps.get(app_id)
        if not previous and len(apps) == MAX_APPS:
            raise ValueError(f'catalog is full ({MAX_APPS} packages)')
        if previous and previous[0] != package:
            old = tuple(map(int, previous[0]['version'].split('.')))
            new = tuple(map(int, package['version'].split('.')))
            if new <= old:
                raise ValueError(f"{app_id} already has version {previous[0]['version']}. Increase the version to publish changes.")
        changed = not previous or previous[0] != package
        if changed:
            write_atomic(destination, (json.dumps(package, indent=2) + '\n').encode('ascii'))
        if preview:
            apps[app_id] = (package, encoded)
            write_atomic(preview, pack_apps(apps))
    if changed:
        return f"Published {package['title']} {package['version']}."
    return f"{package['title']} {package['version']} is already published."


def generate_header(data):
    rows = ['    ' + ', '.join(f'0x{byte:02x}' for byte in data[i:i + 16]) + ',' for i in range(0, len(data), 16)]
    return ('/* Generated by tools/catalog.py. */\n#pragma once\n'
            'static const unsigned char windowsill_default_catalog[] = {\n' + '\n'.join(rows) + '\n};\n').encode('ascii')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--catalog', type=Path, default=DEFAULT_CATALOG, help='Directory of published package JSON files')
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('add', help='Publish a package to a local Mac catalog').add_argument('file', type=Path)
    commands.add_parser('pack', help='Export the catalog for runtime installation').add_argument('file', type=Path)
    commands.add_parser('generate', help='Generate the firmware fallback header').add_argument('file', type=Path)
    serve = commands.add_parser('serve', help='Open a browser catalog on this Mac')
    serve.add_argument('--port', type=int, default=8776)
    serve.add_argument('--preview', type=Path, default=ROOT / 'build-sim/catalog.lxpk', help='Catalog read by the Mac preview')
    args = parser.parse_args()
    try:
        if args.command == 'serve':
            from catalog_server import serve_catalog
            serve_catalog(args.catalog, args.preview, args.port)
            return
        if args.command == 'add':
            print(publish(args.catalog, read_package(args.file)))
            return
        apps = read_catalog(args.catalog)
        data = pack_apps(apps)
        if args.file.resolve().parent == args.catalog.resolve() and args.file.suffix.lower() == '.json':
            raise ValueError('Output must be separate from the package JSON files.')
        write_atomic(args.file, generate_header(data) if args.command == 'generate' else data)
        print(f'{args.file}: {len(apps)} packages, {len(data)} catalog bytes')
    except (OSError, ValueError) as error:
        parser.exit(1, f'Catalog error: {error}\n')


if __name__ == '__main__':
    main()
