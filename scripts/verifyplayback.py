"""Native playback regression after recording-tool/camera initialization; no screen capture."""
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--exe', type=Path, required=True, help='recorder_studio_test.exe')
parser.add_argument('--ffmpeg-bin', type=Path, required=True)
parser.add_argument('--source', type=Path, help='Optional existing recording; never modified')
args = parser.parse_args()
with tempfile.TemporaryDirectory(prefix='recorder-playback-') as folder:
    source = args.source.resolve() if args.source else Path(folder) / '媒体回归.mp4'
    if not args.source:
        subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-f', 'lavfi', '-i',
                        'testsrc2=size=640x360:rate=30:duration=8', '-f', 'lavfi', '-i',
                        'sine=frequency=440:sample_rate=48000:duration=8', '-c:v', 'libopenh264',
                        '-pix_fmt', 'yuv420p', '-c:a', 'aac', '-ac', '2', str(source)], check=True, timeout=30)
    result = subprocess.run([str(args.exe), '--after-camera', str(source)], capture_output=True, timeout=45)
    assert result.returncode == 0, result.stderr.decode('utf-8', 'replace')
    print(result.stderr.decode('utf-8', 'replace').strip())
print('PASS: camera-first initialization, Unicode media, subtitle entry, playback/pause/seek/volume/steady 2x')
