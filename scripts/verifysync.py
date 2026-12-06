"""Fullscreen flash + test tone: measure recorded system audio/video offsets.
Explicitly run on an active desktop. Escape cancels the owned recording session.
"""
import argparse
import array
import json
import math
from pathlib import Path
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
parser.add_argument('--output', required=True, type=Path)
parser.add_argument('--duration', default=20, type=int)
parser.add_argument('--audio', choices=('system', 'mix'), default='system')
parser.add_argument('--windowed', action='store_true', help='Capture the fixture window without occupying the whole desktop')
args = parser.parse_args()
assert 15 <= args.duration <= 3600
args.output.parent.mkdir(parents=True, exist_ok=True)
assert not args.output.exists() and not Path(str(args.output) + '.part').exists()
stimulus = Path(args.exe).with_name('recorder_sync_stimulus.exe')
assert stimulus.exists(), 'Build recorder_sync_stimulus first'

def command(*arguments):
    result = subprocess.run([args.exe, *map(str, arguments)], capture_output=True, timeout=35)
    assert result.returncode == 0, result.stderr.decode('utf-8', 'replace')
    return json.loads(result.stdout)

assert 'token' not in command('--status'), 'Another recording session is already running'
owned_token = None
helper = None
report = None
ready_path = args.output.with_suffix('.stimulus.log')
helper_log = ready_path.open('wb')
helper_errors = args.output.with_suffix('.stimulus.stderr.log').open('wb')
try:
    helper = subprocess.Popen([str(stimulus), *(['--windowed'] if args.windowed else [])], stdout=helper_log, stderr=helper_errors)
    deadline = time.monotonic() + 10
    while b'READY' not in ready_path.read_bytes():
        assert helper.poll() is None and time.monotonic() < deadline, 'Stimulus did not initialize'
        time.sleep(.02)
    target = []
    if args.windowed:
        matches = [w for w in command('--list-windows')['windows'] if w['title'] == 'Recorder synchronization fixture']
        assert len(matches) == 1, matches
        target = ['--window-handle', matches[0]['handle']]
    initial = command('--start', '--res', '1280x720', '--audio', args.audio, '--output', args.output, *target)
    owned_token = initial['token']
    began = time.monotonic()
    while time.monotonic() - began < args.duration:
        assert helper.poll() is None, f'Stimulus closed at {time.monotonic() - began:.1f}s with exit {helper.returncode}'
        time.sleep(.1)
    current = command('--status')
    assert current.get('token') == owned_token, 'Recording session ownership changed'
    report = command('--stop', '--expected-token', owned_token)
finally:
    if helper is not None and helper.poll() is None:
        helper.terminate()
        helper.wait(timeout=5)
    helper_log.close()
    helper_errors.close()
    if owned_token is not None and report is None:
        current = command('--status')
        if current.get('token') == owned_token:
            command('--stop', '--expected-token', owned_token)
assert report is not None
args.output.with_suffix('.stdout.json').write_text(json.dumps(report), encoding='utf-8')
events = list(range(3, args.duration, 5))
actual_duration = report['duration_sec']

def decode(*options):
    return subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-i', str(args.output),
                           *options], capture_output=True, check=True, timeout=180).stdout

# Downsampled full-frame brightness isolates the full-screen flash from the dark background.
pixels = decode('-map', '0:v', '-vf', 'scale=64:36,format=gray', '-f', 'rawvideo', '-')
video_onsets = []
previous = False
for frame, offset in enumerate(range(0, len(pixels), 64 * 36)):
    bright = sum(pixels[offset:offset + 64 * 36]) / (64 * 36) > 180
    if bright and not previous:
        video_onsets.append(frame / 30)
    previous = bright
samples = array.array('f', decode('-map', '0:a', '-ac', '1', '-ar', '48000', '-f', 'f32le', '-'))
audio_onsets = []
previous = False
for offset in range(0, len(samples), 480):
    block = samples[offset:offset + 480]
    # Matched-frequency amplitude rejects most unrelated music/speech better than total RMS.
    real = sum(value * math.cos(index * 2 * math.pi * 1000 / 48000) for index, value in enumerate(block))
    imaginary = sum(value * math.sin(index * 2 * math.pi * 1000 / 48000) for index, value in enumerate(block))
    loud = 2 * math.sqrt(real * real + imaginary * imaginary) / max(1, len(block)) > .03
    if loud and not previous:
        audio_onsets.append(offset / 48000)
    previous = loud
offsets = []
unused_audio = list(audio_onsets)
for video in video_onsets:
    if unused_audio:
        audio = min(unused_audio, key=lambda value: abs(value - video))
        if abs(audio - video) < 1:
            unused_audio.remove(audio)
            offsets.append({'video_sec': video, 'audio_sec': audio, 'offset_ms': (audio - video) * 1000})
assert len(offsets) >= 3, ('Insufficient flash/tone pairs', video_onsets, audio_onsets)
assert len(offsets) >= math.ceil(len(events) * .8), ('Most flash/tone events were not paired', len(events), offsets)
assert offsets[0]['video_sec'] < 8 and offsets[-1]['video_sec'] > actual_duration - 8, 'Matched events do not cover the recording'
result = {'duration': actual_duration, 'requested_duration': args.duration, 'audio': args.audio, 'events': offsets,
          'max_abs_offset_ms': max(abs(x['offset_ms']) for x in offsets),
          'end_minus_start_ms': offsets[-1]['offset_ms'] - offsets[0]['offset_ms'],
          'note': 'Measures system-rendered test tone. Does not independently verify microphone latency.'}
args.output.with_suffix('.sync.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
print(json.dumps(result))
assert result['max_abs_offset_ms'] <= 120, 'A/V offset exceeded 120ms test tolerance'
assert abs(result['end_minus_start_ms']) <= 80, 'A/V offset changed by more than 80ms'
