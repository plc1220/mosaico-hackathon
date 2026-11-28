"""Serve the local operator's Lumo OS package catalog on loopback."""

from functools import partial
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path

from catalog import ID, MAX_JSON, ROOT, pack_apps, parse_package, publication_lock, publish, read_catalog, write_atomic


class CatalogHandler(BaseHTTPRequestHandler):
    def __init__(self, *args, catalog, preview, **kwargs):
        self.catalog = catalog
        self.preview = preview
        super().__init__(*args, **kwargs)

    def send_body(self, data, content_type, status=200, attachment=None):
        self.send_response(status)
        self.send_header('Content-Type', content_type)
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('Content-Security-Policy', "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'")
        if attachment:
            self.send_header('Content-Disposition', f'attachment; filename="{attachment}"')
        self.end_headers()
        self.wfile.write(data)

    def send_json(self, value, status=200):
        self.send_body(json.dumps(value).encode(), 'application/json; charset=utf-8', status)

    def valid_host(self):
        return self.headers.get_all('Host', []) in ([f'127.0.0.1:{self.server.server_port}'], [f'localhost:{self.server.server_port}'])

    def do_GET(self):
        if not self.valid_host():
            self.send_json({'error': 'Use the local catalog address.'}, 403)
            return
        try:
            if self.path == '/':
                self.send_body((ROOT / 'tools/catalog.html').read_bytes(), 'text/html; charset=utf-8')
            elif self.path == '/catalog.js':
                self.send_body((ROOT / 'tools/catalog.js').read_bytes(), 'text/javascript; charset=utf-8')
            elif self.path == '/art.png':
                self.send_body((ROOT / 'components/app_hello/ui/images/daybreak.png').read_bytes(), 'image/png')
            elif self.path == '/api/apps':
                apps = read_catalog(self.catalog)
                self.send_json([{k: v for k, v in metadata.items() if k != 'pages'} for metadata, _ in apps.values()])
            elif self.path.startswith('/packages/') and self.path.endswith('.json'):
                app_id = self.path[len('/packages/'):-len('.json')]
                if not ID.fullmatch(app_id) or len(app_id) > 24:
                    self.send_json({'error': 'Unknown app.'}, 404)
                    return
                package = read_catalog(self.catalog).get(app_id)
                if not package:
                    self.send_json({'error': 'Unknown app.'}, 404)
                    return
                self.send_body(json.dumps(package[0], indent=2).encode('ascii'), 'application/json', attachment=f'{app_id}.json')
            else:
                self.send_json({'error': 'Unknown path.'}, 404)
        except (OSError, ValueError) as error:
            self.send_json({'error': str(error)}, 500)

    def do_POST(self):
        if not self.valid_host() or self.headers.get_all('Origin', []) != ['http://' + self.headers['Host']]:
            self.send_json({'error': 'Publish from the local catalog page.'}, 403)
            return
        if self.path != '/api/apps':
            self.send_json({'error': 'Unknown path.'}, 404)
            return
        if self.headers.get_content_type() != 'application/json':
            self.send_json({'error': 'Choose a JSON package.'}, 415)
            return
        try:
            lengths = self.headers.get_all('Content-Length', [])
            length = int(lengths[0]) if len(lengths) == 1 and lengths[0].isascii() and lengths[0].isdigit() else -1
            if not 0 < length <= MAX_JSON or self.headers.get('Transfer-Encoding'):
                self.send_json({'error': 'Choose one JSON file of up to 64 KiB.'}, 413)
                return
            data = self.rfile.read(length)
            if len(data) != length:
                raise ValueError('Incomplete package upload.')
            message = publish(self.catalog, parse_package(data), self.preview)
            self.send_json({'message': message})
        except ValueError as error:
            self.send_json({'error': str(error)}, 400)
        except OSError as error:
            self.send_json({'error': str(error)}, 500)


def serve_catalog(directory: Path, preview: Path, port: int):
    if not 0 <= port <= 65535:
        raise ValueError('Port must be between 0 and 65535.')
    if preview.resolve().parent == directory.resolve() and preview.suffix.lower() == '.json':
        raise ValueError('The preview catalog must be separate from its source JSON files.')
    preview.parent.mkdir(parents=True, exist_ok=True)
    handler = partial(CatalogHandler, catalog=directory, preview=preview)
    with ThreadingHTTPServer(('127.0.0.1', port), handler) as server:
        with publication_lock(directory):
            write_atomic(preview, pack_apps(read_catalog(directory)))
        print(f'Local app catalog: http://127.0.0.1:{server.server_port}/', flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass
