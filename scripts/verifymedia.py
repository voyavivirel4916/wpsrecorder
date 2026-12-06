"""Decode real cut/join exports, including silent inputs and protected destinations."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--ffmpeg-bin', required=True, type=Path)
args = parser.parse_args()

def run(command, success=True):
    result = subprocess.run(list(map(str, command)), capture_output=True, timeout=90)
    assert (result.returncode == 0) == success, (command, result.returncode, result.stderr.decode('utf-8', 'replace'))
    return result.stdout

ffmpeg = args.ffmpeg_bin / 'ffmpeg.exe'
with tempfile.TemporaryDirectory(prefix='recorder-media-') as folder:
    root = Path(folder)
    red, blue = root / '红色.mp4', root / '蓝色.mp4'
    run([ffmpeg, '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=320x180:r=30', '-f', 'lavfi', '-i',
         'sine=frequency=600:sample_rate=48000', '-t', '2', '-c:v', 'libopenh264', '-b:v', '500k', '-c:a', 'aac', red])
    run([ffmpeg, '-v', 'error', '-f', 'lavfi', '-i', 'color=blue:s=240x320:r=24', '-t', '2',
         '-c:v', 'libopenh264', '-b:v', '500k', blue])
    project = {'width': 320, 'height': 240, 'fps': 30, 'bitrate_kbps': 1000,
               'segments': [{'source': str(red), 'in_sec': .25, 'out_sec': 1.25},
                            {'source': str(blue), 'in_sec': .5, 'out_sec': 1.5}]}
    project_file = root / '剪辑.json'
    project_file.write_text(json.dumps(project), encoding='utf-8')
    for extension in ('mp4', 'mov', 'avi', 'flv', 'wav'):
        output = root / f'结果.{extension}'
        report = json.loads(run([args.exe, '--export', '--project', project_file, '--output', output]))
        assert report['ok'] and output.exists() and not Path(str(output) + '.part').exists(), report
        probe = json.loads(run([args.ffmpeg_bin / 'ffprobe.exe', '-v', 'error', '-show_streams', '-show_format', '-of', 'json', output]))
        assert abs(float(probe['format']['duration']) - 2) < .16, probe
        run([ffmpeg, '-v', 'error', '-i', output, '-f', 'null', '-'])
        if extension != 'wav':
            for second, channel in ((.5, 0), (1.5, 2)):
                pixel = run([ffmpeg, '-v', 'error', '-ss', second, '-i', output, '-frames:v', '1',
                             '-vf', 'crop=80:80:120:80,scale=1:1', '-pix_fmt', 'rgb24', '-f', 'rawvideo', '-'])
                assert len(pixel) == 3 and pixel[channel] > 160, (extension, second, pixel)
        original = output.read_bytes()
        run([args.exe, '--export', '--project', project_file, '--output', output], success=False)
        assert output.read_bytes() == original
    import array
    samples = array.array('f', run([ffmpeg, '-v', 'error', '-i', root / '结果.wav', '-ac', '1', '-f', 'f32le', '-']))
    assert max(abs(value) for value in samples[12000:36000]) > .02
    assert max(abs(value) for value in samples[65000:85000]) < .002
    delayed = root / 'delayed.mp4'
    run([ffmpeg, '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=320x180:r=30', '-itsoffset', '0.5',
         '-f', 'lavfi', '-i', 'sine=frequency=600:sample_rate=48000', '-t', '2', '-c:v', 'libopenh264', '-c:a', 'aac', delayed])
    delayed_project = dict(project, segments=[{'source': str(delayed), 'in_sec': 0, 'out_sec': 2}])
    project_file.write_text(json.dumps(delayed_project), encoding='utf-8')
    delayed_output = root / 'delayed.wav'
    run([args.exe, '--export', '--project', project_file, '--output', delayed_output])
    delayed_samples = array.array('f', run([ffmpeg, '-v', 'error', '-i', delayed_output, '-ac', '1', '-f', 'f32le', '-']))
    assert max(abs(value) for value in delayed_samples[2000:14000]) < .002, 'Leading audio delay was removed'
    assert max(abs(value) for value in delayed_samples[34000:44000]) > .02, 'Delayed voice disappeared'
    project['segments'][0]['out_sec'] = 9
    project_file.write_text(json.dumps(project), encoding='utf-8')
    run([args.exe, '--export', '--project', project_file, '--output', root / 'invalid.mp4'], success=False)
    assert not (root / 'invalid.mp4').exists()
    project['segments'] = [{'source': str(red), 'in_sec': .001, 'out_sec': .002}]
    project_file.write_text(json.dumps(project), encoding='utf-8')
    run([args.exe, '--export', '--project', project_file, '--output', root / 'empty.mp4'], success=False)
    assert not (root / 'empty.mp4').exists()
    sparse = root / 'sparse.mp4'
    run([ffmpeg, '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=320x180:r=1', '-f', 'lavfi', '-i',
         'sine=frequency=600:sample_rate=48000', '-t', '2', '-c:v', 'libopenh264', '-c:a', 'aac', sparse])
    project['segments'] = [{'source': str(sparse), 'in_sec': .2, 'out_sec': .8}]
    project_file.write_text(json.dumps(project), encoding='utf-8')
    run([args.exe, '--export', '--project', project_file, '--output', root / 'no-frames.mp4'], success=False)
    assert not (root / 'no-frames.mp4').exists()
    print('PASS: accurate cuts/join, mixed dimensions/FPS, tone+silence, MP4/MOV/AVI/FLV/WAV, Unicode, no overwrite, invalid interval')
