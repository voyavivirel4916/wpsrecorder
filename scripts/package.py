"""Build portable coursework ZIP and a self-extracting offline installer, outside Git."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import urllib.request
import zipfile
import io

parser = argparse.ArgumentParser()
parser.add_argument('--runtime', type=Path, required=True)
parser.add_argument('--qt-root', type=Path, required=True)
parser.add_argument('--vc-runtime', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--sample', type=Path, required=True)
parser.add_argument('--name', default='mrx')
args = parser.parse_args()
repo = Path(__file__).resolve().parents[1]
output = args.output.resolve()
assert not output.is_relative_to(repo), 'Binary delivery must remain outside the source tree'
assert args.name.replace('_', '').isalnum()
output.mkdir(parents=True, exist_ok=True)
delivery = output / args.name
assert not delivery.exists(), 'Choose a fresh delivery directory'
runtime = delivery / 'exe_cli'
runtime.mkdir(parents=True)
for name in ('wpsrecorder.exe', 'wpsrecorder_cli.exe', 'ffmpeg.exe', 'ffprobe.exe', 'ui_zh_CN.json'):
    shutil.copy2(args.runtime / name, runtime / name)
for file in args.runtime.glob('*.dll'):
    if 'test' not in file.name.lower() and 'multimediaquick' not in file.name.lower():
        shutil.copy2(file, runtime / file.name)
for folder in ('platforms', 'mediaservice', 'audio', 'ai'):
    shutil.copytree(args.runtime / folder, runtime / folder)
for file in args.vc_runtime.glob('*.dll'):
    shutil.copy2(file, runtime / file.name)
    for folder in ('ai/whisper', 'ai/sherpa'):
        shutil.copy2(file, runtime / folder / file.name)
assert (runtime / 'vcruntime140.dll').is_file(), 'VC runtime was not provided'
licenses = runtime / 'licenses'
licenses.mkdir()
for notice in (args.qt_root / 'share').glob('*/copyright'):
    shutil.copy2(notice, licenses / (notice.parent.name + '.txt'))
(runtime / 'docs').mkdir()
for name in ('ARCHITECTURE.md', 'BUILD-RUN.md', 'CLI.md', 'QUICKSTART.md', 'DEPENDENCIES.json', 'AI-DEPENDENCIES.json'):
    shutil.copy2(repo / 'docs' / name, runtime / 'docs' / name)
shutil.copy2(repo / 'ReadMe.md', runtime / 'ReadMe.md')
(runtime / 'qt.conf').write_text('[Paths]\nPrefix=.\nPlugins=.\n', encoding='utf-8')
sources = {
    'whisper-MIT.txt': 'https://raw.githubusercontent.com/ggml-org/whisper.cpp/v1.7.6/LICENSE',
    'sherpa-Apache-2.0.txt': 'https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/v2.0.3/LICENSE',
    'onnxruntime-MIT.txt': 'https://pypi.org/pypi/onnxruntime/1.28.0/json',
    'onnxruntime-ThirdPartyNotices.txt': 'https://pypi.org/pypi/onnxruntime/1.28.0/json',
    'whisper-model-MIT.txt': 'https://raw.githubusercontent.com/openai/whisper/main/LICENSE',
    'AISHELL3-model-card.md': 'https://huggingface.co/csukuangfj/vits-zh-aishell3/raw/main/README.md',
    'FFmpeg-LGPL.txt': 'https://raw.githubusercontent.com/FFmpeg/FFmpeg/n8.1/COPYING.LGPLv2.1',
    'LGPL-3.0.txt': 'https://raw.githubusercontent.com/qt/qtbase/v5.15.11-lts-lgpl/LICENSE.LGPL3',
    'GPL-3.0.txt': 'https://raw.githubusercontent.com/qt/qtbase/v5.15.11-lts-lgpl/LICENSE.GPL3',
}
cache = output / 'license-cache'
cache.mkdir(exist_ok=True)
if not (cache / 'onnxruntime-ThirdPartyNotices.txt').exists():
    with urllib.request.urlopen(sources['onnxruntime-MIT.txt'], timeout=60) as response:
        release = json.load(response)
    wheel = next(item for item in release['urls'] if 'cp311' in item['filename'] and 'win_amd64' in item['filename'])
    with urllib.request.urlopen(wheel['url'], timeout=90) as response:
        data = response.read()
    assert hashlib.sha256(data).hexdigest() == wheel['digests']['sha256'], 'License archive hash mismatch'
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        (cache / 'onnxruntime-MIT.txt').write_bytes(archive.read('onnxruntime/LICENSE'))
        (cache / 'onnxruntime-ThirdPartyNotices.txt').write_bytes(archive.read('onnxruntime/ThirdPartyNotices.txt'))
    (cache / 'onnxruntime-license-source.json').write_text(json.dumps(wheel, indent=2), encoding='utf-8')
for name, url in sources.items():
    path = cache / name
    if not path.exists():
        request = urllib.request.Request(url, headers={'User-Agent': 'WpsRecorderCourse/1.0'})
        with urllib.request.urlopen(request, timeout=60) as response:
            path.write_bytes(response.read())
    shutil.copy2(path, licenses / name)
shutil.copy2(runtime / 'ai/melo/LICENSE', licenses / 'Melo-model-MIT.txt')
shutil.copy2(cache / 'onnxruntime-license-source.json', licenses / 'ONNX-license-source.json')
(licenses / 'SOURCES.json').write_text(json.dumps(sources, indent=2), encoding='utf-8')
config = subprocess.run([str(runtime / 'ffmpeg.exe'), '-buildconf'], capture_output=True, check=True)
(licenses / 'FFmpeg-buildconf.txt').write_bytes(config.stdout + config.stderr)
manifest = []
for file in sorted(runtime.rglob('*')):
    if file.is_file():
        with file.open('rb') as stream:
            manifest.append(hashlib.file_digest(stream, 'sha256').hexdigest() + '\t' + file.relative_to(runtime).as_posix())
(runtime / 'SHA256SUMS.txt').write_text('\n'.join(manifest) + '\n', encoding='utf-8')
sample = delivery / 'sample'
sample.mkdir()
shutil.copy2(args.sample, sample / 'wpsrecorder-demo.mp4')
payload = output / 'installer-payload.zip'
with zipfile.ZipFile(payload, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
    for file in sorted(runtime.rglob('*')):
        if file.is_file(): archive.write(file, file.relative_to(runtime).as_posix())
compiler = Path('C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe')
framework = compiler.parent
subprocess.run([str(compiler), '/nologo', '/target:winexe', '/platform:x64', '/optimize+',
                '/reference:System.Windows.Forms.dll', '/reference:System.Drawing.dll',
                '/reference:' + str(framework / 'System.IO.Compression.dll'),
                '/reference:' + str(framework / 'System.IO.Compression.FileSystem.dll'),
                '/resource:' + str(payload) + ',payload.zip', '/out:' + str(output / 'WpsRecorder-Setup.exe'),
                str(repo / 'src/installer/setup.cs')], check=True)
archive_path = output / (args.name + '.zip')
with zipfile.ZipFile(archive_path, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
    for file in sorted(delivery.rglob('*')):
        if file.is_file(): archive.write(file, file.relative_to(delivery).as_posix())
for file in (archive_path, output / 'WpsRecorder-Setup.exe'):
    with file.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    print(json.dumps({'path': str(file), 'bytes': file.stat().st_size, 'sha256': digest}), flush=True)
print('PASS: portable ZIP and offline installer built outside Git', flush=True)
