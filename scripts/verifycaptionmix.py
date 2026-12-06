"""Check subtitle retiming pixels, clipped-away cues, and delayed narration energy."""
import argparse
import array
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--exe', type=Path, required=True)
parser.add_argument('--ffmpeg-bin', type=Path, required=True)
args = parser.parse_args()
with tempfile.TemporaryDirectory(prefix='recorder-caption-') as folder:
    root = Path(folder)
    def ff(*options):
        return subprocess.run([str(args.ffmpeg_bin / 'ffmpeg.exe'), '-v', 'error', *map(str, options)], capture_output=True, check=True).stdout
    source = root / 'source.mp4'
    voice = root / 'voice.wav'
    ff('-f', 'lavfi', '-i', 'color=black:s=640x360:r=30:d=4', '-f', 'lavfi', '-i', 'anullsrc=r=48000:cl=stereo', '-t', '4', '-c:v', 'libopenh264', '-c:a', 'aac', source)
    ff('-f', 'lavfi', '-i', 'sine=frequency=880:sample_rate=48000:duration=1', voice)
    srt = root / '字幕.srt'
    srt.write_text('1\n00:00:01,500 --> 00:00:02,500\nSubtitle Test 字幕\n\n', encoding='utf-8')
    project = {'segments': [{'source': str(source), 'in_sec': 1, 'out_sec': 3}], 'width': 640, 'height': 360,
               'subtitle_file': str(srt), 'subtitle_source': str(source), 'narration_file': str(voice),
               'narration_offset_sec': .5, 'original_gain': 0, 'narration_gain': 1}
    def export(name):
        config = root / 'project.json'
        config.write_text(json.dumps(project), encoding='utf-8')
        output = root / name
        result = subprocess.run([str(args.exe), '--export', '--project', str(config), '--output', str(output)], capture_output=True, timeout=60)
        assert result.returncode == 0, result.stderr.decode('utf-8', 'replace')
        return output
    output = export('burn.mp4')
    def bright(second):
        pixels = ff('-ss', second, '-i', output, '-frames:v', '1', '-vf', 'crop=640:130:0:230,format=gray', '-f', 'rawvideo', '-')
        return sum(value > 140 for value in pixels)
    assert bright(.2) < 20 and bright(.8) > 150 and bright(1.8) < 20, 'Subtitle not retimed to cut origin'
    samples = array.array('f', ff('-i', output, '-map', '0:a', '-ar', '48000', '-ac', '1', '-f', 'f32le', '-'))
    def rms(start, end):
        part = samples[int(start*48000):int(end*48000)]
        return (sum(x*x for x in part) / len(part)) ** .5
    assert rms(.1, .3) < .001 and rms(.7, 1) > .03 and rms(1.7, 1.9) < .001, 'Narration delay or mix duration incorrect'
    project['segments'][0].update(in_sec=0, out_sec=1)
    export('outside.mp4')
    project['subtitle_file'] = ''
    project['narration_gain'] = 0
    quiet = export('muted.mp4')
    pcm = array.array('f', ff('-i', quiet, '-map', '0:a', '-f', 'f32le', '-'))
    assert max(abs(x) for x in pcm) < .001, 'Narration gain ignored'
    srt.write_text('1\n00:00:00,500 --> 00:00:00,620\nAligned Last Segment\n\n', encoding='utf-8')
    project['subtitle_file'] = str(srt)
    project['segments'] = [{'source': str(source), 'in_sec': 0, 'out_sec': 1.02} for _ in range(32)]
    output = export('many.mp4')
    assert bright(31 * 31 / 30 + .55) > 150, 'Subtitle drifted after 32 fractional-frame cuts'
print('PASS: retimed subtitle pixels, clipped cues, delayed narration, mute gain and playable streams')
