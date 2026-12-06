"""Verify overlays in actual WGC window recordings and PNGs, not only the editor."""
import argparse
import json
from pathlib import Path
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
parser.add_argument('--directory', required=True, type=Path)
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)

def command(*values):
    result = subprocess.run([str(args.exe), *map(str, values)], capture_output=True, timeout=30)
    assert result.returncode == 0, result.stderr
    return json.loads(result.stdout)

def pixel(path, x, y):
    raw = subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-i', str(path), '-frames:v', '1',
                          '-vf', 'scale=320:180', '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-'], capture_output=True, check=True).stdout
    return raw[(y * 320 + x) * 3:(y * 320 + x) * 3 + 3]

assert 'token' not in command('--status')
fixture = subprocess.Popen([str(args.exe.with_name('recorder_capture_fixture.exe'))])
try:
    for _ in range(30):
        windows = command('--list-windows')['windows']
        matches = [item for item in windows if item['title'] == 'Recorder capture fixture']
        if matches:
            break
        time.sleep(.1)
    assert len(matches) == 1
    camera = args.directory / 'camera.png'
    subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-f', 'lavfi', '-i', 'color=lime:s=160x90',
                    '-frames:v', '1', str(camera)], check=True)
    pen = {'tool': 'pen', 'color': '#0000ff', 'width': 100, 'points': [[.1, .4], [.9, .4]]}
    state = {'strokes': [pen], 'camera': {'enabled': True, 'path': str(camera), 'rect': [.65, .6, .25, .25]}}
    state_file = args.directory / 'overlay.json'
    state_file.write_text(json.dumps(state), encoding='utf-8')
    for screenshot in (False, True):
        output = args.directory / ('overlay.png' if screenshot else 'overlay.mp4')
        arguments = ['--screenshot'] if screenshot else ['--record', '--duration', 2, '--res', '640x360']
        command(*arguments, '--window-handle', matches[0]['handle'], '--overlay-state', state_file, '--output', output)
        blue = pixel(output, 160, 72)
        green = pixel(output, 260, 135)
        assert blue[2] > 160 and blue[0] < 100, blue
        assert green[1] > 160 and green[0] < 100, green
    state['strokes'].append(dict(pen, tool='eraser'))
    state['camera']['enabled'] = False
    state_file.write_text(json.dumps(state), encoding='utf-8')
    output = args.directory / 'erased.png'
    command('--screenshot', '--window-handle', matches[0]['handle'], '--overlay-state', state_file, '--output', output)
    red = pixel(output, 80, 72)
    assert red[0] > 180 and red[2] < 70, red
    print('PASS: encoded window overlays, PNG overlays, synthetic camera placement, eraser preserves source pixels')
finally:
    fixture.terminate()
    fixture.wait(timeout=5)
