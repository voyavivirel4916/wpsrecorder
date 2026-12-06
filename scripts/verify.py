"""Integration contract: execute the real binary and fully decode the output."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
parser.add_argument('--skip-recording', action='store_true')
args = parser.parse_args()

def run(command, success=True, error=None):
    result = subprocess.run([str(x) for x in command], capture_output=True, timeout=60)
    assert (result.returncode == 0) == success, (command, result.returncode, result.stderr.decode('utf-8', 'replace'))
    if error is not None:
        assert error in result.stderr.decode('utf-8', 'replace'), result.stderr
    return result.stdout.decode('utf-8', 'replace')

assert 'wpsrecorder_cli' in run([args.exe, '--version'])
for options in [[], ['--record'], ['--unknown']]:
    run([args.exe, *options], success=False)

with tempfile.TemporaryDirectory(prefix='recorder-验收-') as directory:
    output = Path(directory) / '录制.mp4'
    for options, error in [(['--duration', '0'], 'Invalid duration'),
                           (['--duration', 'nan'], 'Invalid duration'),
                           (['--duration', '1', '--fps', '0'], 'Invalid FPS'),
                           (['--duration', '1', '--fps', '61'], 'Invalid FPS'),
                           (['--duration', '1', '--res', '641x360'], 'even dimensions'),
                           (['--duration', '1', '--res', '1920*1080'], 'WIDTHxHEIGHT'),
                           (['--duration', '1', '--audio', 'invalid'], 'Invalid audio source'),
                           (['--duration', '1', '--bitrate', '-1'], 'Invalid bitrate'),
                           (['--duration', '1', '--window-handle', '0'], 'Invalid window handle'),
                           (['--duration', '1', '--region', '0,0,1,50'], 'Invalid region width'),
                           (['--duration', '1', '--region', '1,2,3'], 'Region must be'),
                           (['--duration', '1', '--window-handle', '123', '--region', '0,0,50,50'], 'mutually exclusive')]:
        run([args.exe, '--record', '--output', output, *options], success=False, error=error)
    if args.skip_recording:
        print(json.dumps({'result': 'PASS', 'scope': 'version and invalid arguments only; no capture started'}))
        raise SystemExit(0)
    report = json.loads(run([args.exe, '--record', '--duration', '2', '--res', '640x360', '--output', output]))
    assert report['frames_written'] == 60, report
    probe = json.loads(run([args.ffmpeg_bin / 'ffprobe.exe', '-v', 'error', '-count_frames',
                           '-show_streams', '-of', 'json', output]))
    stream = probe['streams'][0]
    assert int(stream['nb_read_frames']) == 60, stream
    assert abs(float(stream['duration']) - 2) < .05, stream
    assert (stream['width'], stream['height']) == (640, 360), stream
    run([args.ffmpeg_bin / 'ffmpeg.exe', '-v', 'error', '-i', output, '-f', 'null', '-'])
    original = output.read_bytes()
    run([args.exe, '--record', '--duration', '1', '--output', output], success=False)
    assert output.read_bytes() == original
    run([args.exe, '--record', '--duration', '1', '--output', Path(directory) / 'missing' / 'out.mp4'], success=False)
    print(json.dumps({'result': 'PASS', 'short_capture': report}, ensure_ascii=False))
