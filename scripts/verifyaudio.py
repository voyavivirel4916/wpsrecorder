"""Real WASAPI checks with a known system-playback stimulus; no credentials required."""
import argparse
import array
import json
import math
from pathlib import Path
import struct
import subprocess
import time
import wave
import winsound

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
parser.add_argument('--directory', required=True, type=Path)
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
tone = args.directory / 'tone.wav'
with wave.open(str(tone), 'wb') as output:
    output.setparams((2, 2, 48000, 0, 'NONE', 'not compressed'))
    output.writeframes(b''.join(struct.pack('<hh', int(5000 * math.sin(2 * math.pi * 440 * n / 48000)),
                                          int(5000 * math.sin(2 * math.pi * 440 * n / 48000))) for n in range(48000)))

results = []
for mode, fps in [('system', 30), ('mic', 30), ('mix', 30), ('system', 1)]:
    output = args.directory / f'{mode}-{fps}.mp4'
    if mode != 'mic':
        winsound.PlaySound(str(tone), winsound.SND_FILENAME | winsound.SND_ASYNC | winsound.SND_LOOP)
    result = subprocess.run([args.exe, '--record', '--duration', '3', '--res', '640x360', '--fps', str(fps),
                             '--audio', mode, '--output', str(output)], capture_output=True, timeout=30)
    winsound.PlaySound(None, 0)
    (args.directory / f'{mode}-{fps}.stderr.log').write_bytes(result.stderr)
    if result.returncode:
        results.append({'mode': mode, 'fps': fps, 'result': 'DEVICE_ERROR', 'error': result.stderr.decode('utf-8', 'replace')})
        continue
    report = json.loads(result.stdout)
    assert report['audio_samples'] == 144000, report
    probe = subprocess.run([str(args.ffmpeg_bin / 'ffprobe.exe'), '-v', 'error', '-show_streams', '-of', 'json', str(output)],
                            capture_output=True, check=True)
    streams = json.loads(probe.stdout)['streams']
    audio = next(s for s in streams if s['codec_type'] == 'audio')
    assert audio['codec_name'] == 'aac' and int(audio['sample_rate']) == 48000 and audio['channels'] == 2
    assert abs(float(audio['duration']) - 3) < .03, audio
    raw = subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-i', str(output),
                          '-map', '0:a', '-f', 'f32le', '-'], capture_output=True, check=True)
    samples = array.array('f', raw.stdout)
    rms = math.sqrt(sum(v * v for v in samples) / len(samples))
    if mode != 'mic':
        assert rms > .001, ('Silent system capture', mode, fps, rms, report)
    subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-i', str(output), '-f', 'null', '-'], check=True)
    results.append({'mode': mode, 'fps': fps, 'result': 'PASS', 'decoded_rms': rms, 'report': report})

(args.directory / 'results.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
print(json.dumps(results))
if not any(x['result'] == 'PASS' and x['mode'] == 'system' for x in results):
    raise SystemExit(1)
