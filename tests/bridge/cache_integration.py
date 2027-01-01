"""Controlled origin tests. Python is test tooling, never a player runtime dependency."""
import concurrent.futures
from contextlib import contextmanager, closing
import http.client
import pathlib
import random
import subprocess
import tempfile
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = pathlib.Path(__file__).resolve().parents[2]
DATA = bytes(range(256)) * (20 * 1024 * 1024 // 256) + b"tail"
lock = threading.Lock()
requests = []
active = peak = 0

class Origin(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *args):
        pass
    def do_GET(self):
        global active, peak
        spec = self.headers.get('Range', '')
        assert self.headers.get('Referer') == 'https://www.bilibili.com/'
        assert self.headers.get('Accept-Encoding') == 'identity'
        assert self.headers.get('User-Agent') == 'MPC-Bridge-test'
        with lock:
            active += 1
            peak = max(peak, active)
            requests.append((self.path, spec))
        try:
            first, last = map(int, spec.removeprefix('bytes=').split('-'))
            if self.path in ('/forbidden','/gone'):
                self.send_error(403 if self.path=='/forbidden' else 410); return
            if self.path=='/redirect':
                self.send_response(302); self.send_header('Location','/media'); self.send_header('Connection','close'); self.send_header('Content-Length','0'); self.end_headers(); return
            if self.path == '/slow' and first != last:
                self.close_connection = True
                self.server.slow_started.set()
                self.server.release_slow.wait(20)
                return
            self.send_response(200 if self.path == '/ignore' else 206)
            self.send_header('Content-Range', f'bytes {first + (self.path == "/bad")}-{last}/{len(DATA)}')
            self.send_header('Content-Length', str(last - first + 1))
            self.send_header('ETag', '"fixture-v2"' if self.path == '/changed' and first != last else '"fixture-v1"')
            self.send_header('Connection', 'close')
            self.end_headers()
            body = DATA[first:last + 1]
            if self.path == '/short' and first != last: body = body[:len(body)//2]
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass
        finally:
            with lock:
                active -= 1

def query(route, range=None, method='GET'):
    url = urllib.parse.urlsplit(route)
    with closing(http.client.HTTPConnection(url.hostname, url.port, timeout=12)) as connection:
        connection.request(method, url.path, headers={'Range': range} if range else {})
        with connection.getresponse() as response:
            return response.status, dict(response.getheaders()), response.read()

def start(origin, suffix):
    parent = ROOT / '_bin/bridge/cache-qa'
    parent.mkdir(parents=True, exist_ok=True)
    folder = pathlib.Path(tempfile.mkdtemp(prefix=suffix + '-', dir=parent))
    process = subprocess.Popen([str(ROOT / '_bin/bridge/cache-probe.exe'), origin, str(folder), str(16 * 1024 * 1024)],
                               stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    line = process.stdout.readline().rstrip('\r\n')
    if not line.startswith('ROUTE '):
        process.kill()
        process.communicate()
        raise AssertionError(line)
    return process, line[6:], folder

def stop(process, folder):
    begin = time.monotonic()
    try:
        process.communicate('quit\n', timeout=3)
    except subprocess.TimeoutExpired:
        process.kill()
        process.communicate()
        raise
    assert process.returncode == 0
    assert time.monotonic() - begin < 1.5, 'shutdown latency'
    assert not list(folder.iterdir()), 'session cache was not removed'
    folder.rmdir()

@contextmanager
def probe(origin, suffix):
    process, route, folder = start(origin, suffix)
    try:
        yield process, route, folder
    finally:
        stop(process, folder)

def main():
    with ThreadingHTTPServer(('127.0.0.1', 0), Origin) as server:
        server.daemon_threads = False
        server.slow_started = threading.Event()
        server.release_slow = threading.Event()
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            exercise(server)
        finally:
            server.release_slow.set()
            server.shutdown()
            thread.join()
    assert peak <= 2, peak
    assert active == 0
    print('PASS: exact ranges, concurrent dedup, quota, warm hits, upstream validation, disk recovery, cancellation and cleanup')

def exercise(server):
    origin = f'http://127.0.0.1:{server.server_port}'
    with probe(origin + '/media', 'normal') as (p, route, folder):
        assert route.startswith('http://127.0.0.1:')
        status, headers, body = query(route, method='HEAD')
        assert status == 200 and headers['Content-Length'] == str(len(DATA)) and not body
        rng = random.Random(1978)
        for _ in range(30):
            first = rng.randrange(len(DATA) - 8192)
            last = first + rng.randrange(1, 8192)
            status, headers, body = query(route, f'bytes={first}-{last}')
            assert status == 206 and body == DATA[first:last + 1]
            assert headers['Content-Range'] == f'bytes {first}-{last}/{len(DATA)}'
        for spec, expected in [('bytes=-73', DATA[-73:]), ('bytes=20971520-', DATA[20971520:])]:
            assert query(route, spec)[2] == expected
        assert query(route, f'bytes={len(DATA)}-')[0] == 416
        for spec in ('bytes=0-1,4-5', 'bytes=a-b', 'bytes=18446744073709551616-', 'items=0-1'):
            assert query(route, spec)[0] == 400
        assert query(route + '/invalid', 'bytes=0-3')[0] == 404
        assert query(route, method='POST')[0] == 405
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            values = list(pool.map(lambda _: query(route, 'bytes=18000000-18001000')[2], range(4)))
        assert all(v == DATA[18000000:18001001] for v in values)
        # Bring one previously uncached block into memory, then prove the next read is disk-only.
        assert query(route, 'bytes=19000000-19004000')[2] == DATA[19000000:19004001]
        with lock:
            before = len([r for r in requests if r[1].startswith('bytes=18874368-')])
        assert query(route, 'bytes=19000000-19004000')[2] == DATA[19000000:19004001]
        with lock:
            after = len([r for r in requests if r[1].startswith('bytes=18874368-')])
        assert before == after, 'warm range fetched origin'
        disk = sum(f.stat().st_size for f in folder.rglob('*.block'))
        assert disk <= 16 * 1024 * 1024
    for suffix in ('ignore', 'bad', 'forbidden', 'gone'):
        with probe(origin + '/' + suffix, suffix) as (_, route, _):
            assert not route, 'invalid range origin accepted'
    for suffix in ('changed', 'short'):
        with probe(origin + '/' + suffix, suffix) as (_, route, folder):
            assert route
            assert query(route, 'bytes=18000000-18004000')[0] == 502
            assert not list(folder.rglob('*.block')), 'unvalidated/truncated bytes entered cache'
    with probe(origin + '/redirect', 'redirect') as (_, route, _):
        assert query(route, 'bytes=1048576-1052672')[2] == DATA[1048576:1052673]
    with probe(origin + '/disk', 'write-failure') as (p, route, folder):
        p.stdin.write('idle\n')
        p.stdin.flush()
        assert p.stdout.readline().strip() == 'IDLE'
        session = next(folder.glob('session-*'))
        # Refuse a local write without changing any upstream validation rules.
        destination = session / '1-18.block'
        destination.mkdir()
        spec = 'bytes=18874368-18875000'
        expected = DATA[18874368:18875001]
        status, headers, data = query(route, spec)
        assert status == 206 and data == expected, ('validated bytes lost on disk failure', status)
        assert headers['Content-Range'] == f'bytes 18874368-18875000/{len(DATA)}'
        assert destination.is_dir(), 'an unsuccessful open must not delete an unrelated directory'
        assert query(route, 'bytes=18874800-18874900')[2] == DATA[18874800:18874901]
        with lock:
            assert requests.count(('/disk', 'bytes=18874368-19922943')) == 1
        assert query(route, 'bytes=19922940-19922949')[2] == DATA[19922940:19922950]
        p.stdin.write('status\n')
        p.stdin.flush()
        assert p.stdout.readline().split()[6:] == ['0', '1'], 'disk bypass must not reopen the graph'
        destination.rmdir()
        # Explicit clearing drops volatile hits and immediately permits a new disk write.
        p.stdin.write('clear\nstatus\n')
        p.stdin.flush()
        assert p.stdout.readline().split()[6:] == ['0', '0']
        assert query(route, spec)[2] == expected
        assert destination.read_bytes() == DATA[18874368:19922944]
        with lock:
            assert requests.count(('/disk', 'bytes=18874368-19922943')) == 2
    with probe(origin + '/recover', 'automatic-retry') as (p, route, folder):
        p.stdin.write('idle\nclear\nstatus\n')
        p.stdin.flush()
        assert p.stdout.readline().strip() == 'IDLE'
        assert p.stdout.readline().startswith('STATUS ')
        session = next(folder.glob('session-*'))
        blocker = session / '1-18.block'
        blocker.mkdir()
        assert query(route, 'bytes=18874368-18875000')[2] == DATA[18874368:18875001]
        p.stdin.write('resume\n')
        p.stdin.flush()
        assert p.stdout.readline().strip() == 'RESUMED'
        blocker.rmdir()
        # No tight retry loop. Once the disk is available the next prefetch
        # must succeed without clearing the cache or reopening the player.
        start = time.monotonic()
        while True:
            p.stdin.write('status\n')
            p.stdin.flush()
            status = p.stdout.readline().split()
            assert status[6] == '0'
            if status[7] == '0':
                break
            assert time.monotonic() - start < 12, status
            time.sleep(.1)
        assert time.monotonic() - start > 3, 'disk retry loop was not throttled'
        assert int(status[2]) < 12, status
        assert query(route, 'bytes=19922944-19924000')[2] == DATA[19922944:19924001]
        assert (session / '1-19.block').read_bytes() == DATA[19922944:20971520]
    with probe(origin + '/media', 'lost-block') as (p, route, folder):
        p.stdin.write('idle\n')
        p.stdin.flush()
        assert p.stdout.readline().strip() == 'IDLE'
        spec = 'bytes=18874368-18875000'
        expected = DATA[18874368:18875001]
        assert query(route, spec)[2] == expected
        block = next(folder.glob('session-*/1-18.block'))
        block.unlink()
        status, _, data = query(route, spec)
        assert status == 206 and data == expected, ('lost block', status)
        assert block.read_bytes() == DATA[18874368:19922944]
        # A short local file is not a hit even when the requested slice still fits.
        block.write_bytes(b'?' * len(expected))
        assert query(route, spec)[2] == expected
        assert block.read_bytes() == DATA[18874368:19922944]
        block.unlink()
        p.stdin.write('clear\nstatus\n')
        p.stdin.flush()
        assert p.stdout.readline().startswith('STATUS ')
        assert query(route, spec)[2] == expected
    # The 16 MiB reservation also pays for owner.lock. Only 15 full chunks fit.
    with probe(origin + '/quota', 'quota') as (p, route, folder):
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            p.stdin.write('status\n')
            p.stdin.flush()
            status = p.stdout.readline().split()
            assert status[0] == 'STATUS'
            if int(status[2]) > 16 or (int(status[1]) >= 15 * 1048576 and status[5] == '1'):
                break
            time.sleep(.01)
        assert int(status[2]) == 16 and status[5] == '1', status
        assert len(list(folder.rglob('*.block'))) == 15
        assert query(route, 'bytes=0-1023')[2] == DATA[:1024]
        with lock:
            assert sum(path == '/quota' for path, _ in requests) == 16
    with probe(origin + '/slow', 'slow') as (_, route, _):
        assert route and server.slow_started.wait(10), 'upstream read never started'
        # The server stays blocked until stop() has checked process exit and cleanup.

if __name__ == '__main__':
    main()
