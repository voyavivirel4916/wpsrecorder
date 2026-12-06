"""Cross-process recording, acknowledged pause and finalized stop integration test."""
import argparse
import json
from pathlib import Path
import subprocess
import time

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
parser.add_argument('--directory', required=True, type=Path)
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
events = []

def command(*arguments, success=True):
    result = subprocess.run([args.exe, *map(str, arguments)], capture_output=True, timeout=40)
    assert (result.returncode == 0) == success, (arguments, result.stderr)
    if not success:
        return None
    value = json.loads(result.stdout)
    events.append({'command': list(map(str, arguments)), 'reply': value})
    return value

def idle():
    for _ in range(50):
        if 'token' not in command('--status'):
            return
        time.sleep(.05)
    raise AssertionError('Worker did not exit')

assert command('--status')['state'] == 'idle'
for mode in ('none', 'system'):
    output = args.directory / f'paused-{mode}.mp4'
    start = command('--start', '--output', output, '--res', '640x360', '--audio', mode)
    assert start['state'] == 'recording' and start['ready']
    command('--stop', '--expected-token', 'wrong-session-token', success=False)
    assert command('--status')['token'] == start['token']
    command('--start', '--output', args.directory / 'duplicate.mp4', success=False)
    time.sleep(1)
    status = command('--status')
    assert status['frames_written'] > 0 and status['mem_mb'] > 0 and 0 <= status['cpu_pct'] <= 100
    pause = command('--pause')
    assert pause['paused']
    time.sleep(1.2)
    paused = command('--status')
    assert paused['paused'] and paused['frames_written'] == pause['frames_written']
    assert paused['duration_sec'] == pause['duration_sec']
    resume = command('--resume')
    assert not resume['paused']
    time.sleep(1)
    stopped = command('--stop')
    assert stopped['done'] and output.exists() and not Path(str(output) + '.part').exists()
    probe = subprocess.run([str(args.ffmpeg_bin / 'ffprobe.exe'), '-v', 'error', '-show_streams', '-of', 'json', str(output)], capture_output=True, check=True)
    streams = json.loads(probe.stdout)['streams']
    video = next(s for s in streams if s['codec_type'] == 'video')
    assert abs(float(video['duration']) - stopped['duration_sec']) < .05, (video, stopped)
    assert float(video['duration']) < 3, ('Pause was included', video)
    if mode != 'none':
        audio = next(s for s in streams if s['codec_type'] == 'audio')
        assert abs(float(video['duration']) - float(audio['duration'])) < .05, streams
        assert abs(stopped['audio_samples'] / 48000 - stopped['duration_sec']) < .01
    subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', '-i', str(output), '-f', 'null', '-'], check=True)
    idle()

# Stopping while paused must finalize immediately without resuming or adding pause time.
output = args.directory / 'stop-paused.mp4'
command('--start', '--output', output, '--res', '640x360', '--audio', 'system')
time.sleep(.4)
pause = command('--pause')
time.sleep(.3)
stopped = command('--stop')
assert stopped['frames_written'] == pause['frames_written'] and output.exists()
idle()
command('--stop', success=False)
command('--pause', success=False)
# Two clients may issue opposing transitions before the recording thread observes either.
output = args.directory / 'concurrent-control.mp4'
command('--start', '--output', output, '--res', '640x360')
pause_process = subprocess.Popen([args.exe, '--pause'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
resume_process = subprocess.Popen([args.exe, '--resume'], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
for process in (pause_process, resume_process):
    stdout, stderr = process.communicate(timeout=10)
    assert process.returncode == 0 or b'superseded' in stderr, (process.returncode, stderr)
command('--resume')
time.sleep(.3)
command('--stop')
idle()
# Competing starts must yield exactly one owner, and the loser must not orphan a worker.
competitors = [subprocess.Popen([args.exe, '--start', '--res', '640x360', '--output',
                                str(args.directory / f'racing-{index}.mp4')],
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE) for index in range(2)]
results = [process.communicate(timeout=25) for process in competitors]
assert sum(process.returncode == 0 for process in competitors) == 1, results
command('--stop')
idle()
(args.directory / 'results.json').write_text(json.dumps(events, indent=2), encoding='utf-8')
print('PASS: background start/status, duplicate rejection, no-frame pause, resume, finalized stop, audio duration, stop while paused, concurrent controls and starts')
