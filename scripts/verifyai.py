"""Actual neural narration -> Whisper SRT, protected outputs and audible samples."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--directory', required=True, type=Path)
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
project = args.directory / 'speech.json'
project.write_text(json.dumps({'text': '欢迎使用屏幕录制工具，现在测试字幕和配音功能。', 'voice': 'melo', 'speaker': 0, 'speed': 1, 'volume': .7}), encoding='utf-8')
wave = args.directory / '旁白.wav'
def run(*options, success=True):
    result = subprocess.run([str(args.exe), *map(str, options)], capture_output=True, timeout=180)
    assert (result.returncode == 0) == success, result.stderr
    return result
run('--narrate', '--project', project, '--output', wave)
assert wave.stat().st_size > 100000
original = wave.read_bytes()
run('--narrate', '--project', project, '--output', wave, success=False)
assert original == wave.read_bytes()
project.write_text(json.dumps({'source': str(wave), 'language': 'zh'}), encoding='utf-8')
srt = args.directory / '字幕.srt'
run('--transcribe', '--project', project, '--output', srt)
text = srt.read_text(encoding='utf-8')
assert '-->' in text and len(text) > 30, text
assert not Path(str(srt) + '.part').exists()
print(json.dumps({'result': 'PASS', 'srt': text}, ensure_ascii=True))
