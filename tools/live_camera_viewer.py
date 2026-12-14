"""Show the ESP32-S3 USB JPEG preview at http://127.0.0.1:8765/."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import serial
import threading
import time


MARKER = b"CAMJPG01"
PAGE = b"""<!doctype html><html lang=vi><meta charset=utf-8>
<meta name=viewport content='width=device-width,initial-scale=1'>
<title>OV3660 Live Camera</title>
<style>body{background:#111;color:#eee;font:16px system-ui;text-align:center;margin:2rem}
img{width:min(96vw,960px);image-rendering:auto;border:1px solid #555}
small{display:block;margin:1rem;color:#aaa}</style>
<h1>OV3660 Live Camera</h1><img src='/stream' alt='Live camera'>
<small id=s>Waiting for camera...</small>
<script>setInterval(async()=>{try{const x=await(await fetch('/status')).json();
document.getElementById('s').textContent=x.frames+' frames received, '+x.fps+' FPS preview'+
(x.age_ms===null?'':', last frame '+x.age_ms+' ms ago')}catch{}},1000)</script></html>"""


class CameraState:
    def __init__(self):
        self.condition = threading.Condition()
        self.jpeg = None
        self.frames = 0
        self.last_at = None
        self.started_at = time.monotonic()

    def publish(self, jpeg):
        with self.condition:
            self.jpeg = jpeg
            self.frames += 1
            self.last_at = time.monotonic()
            self.condition.notify_all()


def read_camera(port_name, state):
    camera = serial.Serial(port=None, baudrate=115200, timeout=0.2)
    camera.dtr = False
    camera.rts = False
    camera.port = port_name
    with camera:
        camera.rts = True
        camera.dtr = False
        time.sleep(0.2)
        camera.rts = False
        camera.dtr = camera.dtr
        camera.dtr = True
        pending = bytearray()
        seen = 0
        while True:
            pending.extend(camera.read(max(1, camera.in_waiting)))
            start = pending.find(MARKER)
            if start < 0:
                del pending[:-len(MARKER)]
                continue
            if start:
                del pending[:start]
            if len(pending) < 12:
                continue
            size = int.from_bytes(pending[8:12], 'little')
            if size < 4 or size > 100000:
                del pending[0]
                continue
            while len(pending) < 12 + size:
                pending.extend(camera.read(max(1, camera.in_waiting)))
            jpeg = bytes(pending[12:12 + size])
            del pending[:12 + size]
            seen += 1
            if seen <= 5:
                print(f"frame {seen}: {size} bytes, start={jpeg[:2].hex()}, end={jpeg[-2:].hex()}", flush=True)
            if jpeg.startswith(b'\xff\xd8') and jpeg.endswith(b'\xff\xd9'):
                state.publish(jpeg)


def handler_factory(state):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == '/':
                self.send_response(200)
                self.send_header('Content-Type', 'text/html; charset=utf-8')
                self.send_header('Content-Length', str(len(PAGE)))
                self.end_headers()
                self.wfile.write(PAGE)
            elif self.path == '/status':
                now = time.monotonic()
                with state.condition:
                    duration = max(0.001, now - state.started_at)
                    info = {'frames': state.frames,
                            'fps': round(state.frames / duration, 1),
                            'age_ms': (round((now - state.last_at) * 1000)
                                       if state.last_at else None)}
                body = json.dumps(info).encode()
                self.send_response(200)
                self.send_header('Content-Type', 'application/json')
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == '/snapshot':
                with state.condition:
                    jpeg = state.jpeg
                if jpeg is None:
                    self.send_error(503, 'No frame yet')
                    return
                self.send_response(200)
                self.send_header('Content-Type', 'image/jpeg')
                self.send_header('Cache-Control', 'no-store')
                self.send_header('Content-Length', str(len(jpeg)))
                self.end_headers()
                self.wfile.write(jpeg)
            elif self.path == '/stream':
                self.send_response(200)
                self.send_header('Content-Type', 'multipart/x-mixed-replace; boundary=frame')
                self.send_header('Cache-Control', 'no-store')
                self.end_headers()
                last = 0
                try:
                    while True:
                        with state.condition:
                            state.condition.wait_for(lambda: state.frames > last, timeout=10)
                            last = state.frames
                            jpeg = state.jpeg
                        if jpeg is None:
                            continue
                        self.wfile.write(b'--frame\r\nContent-Type: image/jpeg\r\n')
                        self.wfile.write(f'Content-Length: {len(jpeg)}\r\n\r\n'.encode())
                        self.wfile.write(jpeg + b'\r\n')
                except (BrokenPipeError, ConnectionResetError):
                    pass
            else:
                self.send_error(404)

        def log_message(self, *_):
            pass

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default='COM4')
    parser.add_argument('--listen', default='127.0.0.1')
    parser.add_argument('--http-port', type=int, default=8765)
    args = parser.parse_args()
    state = CameraState()
    threading.Thread(target=read_camera, args=(args.port, state), daemon=True).start()
    ThreadingHTTPServer((args.listen, args.http_port), handler_factory(state)).serve_forever()


if __name__ == '__main__':
    main()
