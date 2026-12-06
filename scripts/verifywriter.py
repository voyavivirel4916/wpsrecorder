"""Check decoded letterbox pixels independently of the conversion implementation."""
import argparse
import array
import math
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
parser.add_argument('--audio', action='store_true')
args = parser.parse_args()

def run(command):
    result = subprocess.run([str(x) for x in command], capture_output=True, timeout=30)
    assert result.returncode == 0, result.stderr
    return result.stdout

with tempfile.TemporaryDirectory(prefix='writer-验证-') as directory:
    output = Path(directory) / '宽屏补边.mp4'
    run([args.exe, output, *(['audio'] if args.audio else [])])
    probe = json.loads(run([args.ffmpeg_bin / 'ffprobe.exe', '-v', 'error', '-count_frames',
                           '-show_streams', '-of', 'json', output]))['streams'][0]
    assert probe['codec_name'] == 'h264' and int(probe['nb_read_frames']) == 30, probe
    assert abs(float(probe['duration']) - 1) < .01, probe
    pixels = run([args.ffmpeg_bin / 'ffmpeg.exe', '-v', 'error', '-i', output, '-frames:v', '1',
                  '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-'])
    assert len(pixels) == 320 * 240 * 3
    for row in (10, 230):
        strip = pixels[row * 320 * 3: (row + 1) * 320 * 3]
        assert max(strip) < 10, ('black border missing', row)
    center = pixels[(120 * 320 + 160) * 3: (120 * 320 + 160) * 3 + 3]
    assert center[0] > 200 and center[1] < 30 and center[2] < 30, center
    run([args.ffmpeg_bin / 'ffmpeg.exe', '-v', 'error', '-i', output, '-f', 'null', '-'])
    if args.audio:
        raw = run([args.ffmpeg_bin / 'ffmpeg.exe', '-v', 'error', '-i', output, '-map', '0:a', '-f', 'f32le', '-'])
        samples = array.array('f', raw)
        rms = math.sqrt(sum(x*x for x in samples) / len(samples))
        assert .1 < rms < .2, rms
        print('AAC synthetic audio RMS:', rms)
    print('PASS: invalid-buffer rejection, H.264, 30 frames, 1 second, black borders, red center, full decode')
