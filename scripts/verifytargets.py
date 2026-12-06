"""Capture only the known colored fixture; verify decoded crops and target lifecycle."""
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
evidence = []

def command(*arguments, success=True):
    result = subprocess.run([str(args.exe), *map(str, arguments)], capture_output=True, timeout=30)
    assert (result.returncode == 0) == success, (arguments, result.returncode, result.stderr)
    if not success:
        return None
    value = json.loads(result.stdout)
    evidence.append({'command': list(map(str, arguments)), 'result': value})
    return value

def find_fixture():
    for _ in range(30):
        windows = command('--list-windows')['windows']
        matches = [w for w in windows if w['title'] == 'Recorder capture fixture']
        if matches:
            assert len(matches) == 1
            return matches[0]
        time.sleep(.1)
    raise AssertionError('Fixture window missing')

def pixels(path, seconds=0):
    result = subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-ss', str(seconds), '-i', str(path),
                             '-frames:v', '1', '-vf', 'scale=320:180', '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-'],
                            capture_output=True, check=True)
    assert len(result.stdout) == 320 * 180 * 3
    return result.stdout

def point(data, x, y):
    return data[(y * 320 + x) * 3:(y * 320 + x) * 3 + 3]

assert 'token' not in command('--status'), 'Another recording is running'
fixture = subprocess.Popen([str(args.exe.with_name('recorder_capture_fixture.exe'))])
try:
    window = find_fixture()
    shot = args.directory / 'window.png'
    command('--screenshot', '--window-handle', window['handle'], '--output', shot)
    data = pixels(shot)
    assert point(data, 80, 100)[0] > 180 and point(data, 240, 100)[1] > 150
    # A small rectangle safely inside the red half, expressed in physical desktop coordinates.
    x = window['x'] + window['width'] // 4
    y = window['y'] + window['height'] // 2
    region = f'{x},{y},80,60'
    crop = args.directory / 'region.png'
    result = command('--screenshot', '--region', region, '--output', crop)
    assert (result['width'], result['height']) == (80, 60)
    center = point(pixels(crop), 160, 90)
    assert center[0] > 180 and center[1] < 70 and center[2] < 70, center
    original = crop.read_bytes()
    command('--screenshot', '--region', region, '--output', crop, success=False)
    assert crop.read_bytes() == original
    command('--record', '--duration', 1, '--res', '320x240', '--region', region,
            '--output', args.directory / 'region.mp4')
    center = point(pixels(args.directory / 'region.mp4'), 160, 90)
    assert center[0] > 180 and center[1] < 70, center
    command('--screenshot', '--region', '-99999,-99999,80,60', '--output', args.directory / 'outside.png', success=False)
finally:
    fixture.terminate()
    fixture.wait(timeout=5)
time.sleep(1.2)

for minimize in (False, True):
    fixture = subprocess.Popen([str(args.exe.with_name('recorder_capture_fixture.exe')), '--dynamic', *(['--minimize'] if minimize else [])])
    try:
        window = find_fixture()
        output = args.directory / ('minimize.mp4' if minimize else 'resize-close.mp4')
        report = command('--record', '--duration', 9, '--res', '640x360', '--window-handle', window['handle'], '--output', output)
        assert report['stop_reason'] == ('window_minimized' if minimize else 'window_closed'), report
        assert 2.5 < report['duration_sec'] < 6, report
        for seconds in (.3, 3.2, 3.8, 4.7):
            data = pixels(output, seconds)
            assert point(data, 80, 100)[0] > 160 and point(data, 240, 100)[1] > 120, (seconds, point(data, 80, 100), point(data, 240, 100))
        subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-i', str(output), '-f', 'null', '-'], check=True)
        assert not Path(str(output) + '.part').exists()
    finally:
        if fixture.poll() is None:
            fixture.terminate()
        fixture.wait(timeout=5)
    time.sleep(1.2)
(args.directory / 'results.json').write_text(json.dumps(evidence, indent=2), encoding='utf-8')
print('PASS: window PNG, physical crop PNG/video, no overwrite, move/resize follow, close/minimize auto-finalize, full decode')
