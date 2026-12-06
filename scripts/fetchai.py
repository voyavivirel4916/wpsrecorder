"""Fetch official inference tools/models outside the source tree, retaining archive hashes."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import urllib.request
import tarfile
import zipfile

parser = argparse.ArgumentParser()
parser.add_argument('--directory', required=True, type=Path)
parser.add_argument('--extract', action='store_true')
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
pins = {item['name']: item for item in json.loads((Path(__file__).resolve().parents[1] / 'docs/AI-DEPENDENCIES.json').read_text(encoding='utf-8'))}
assets = {
    'whisper-v1.7.6-x64.zip': 'https://github.com/ggml-org/whisper.cpp/releases/download/v1.7.6/whisper-bin-x64.zip',
    'sherpa-onnx-v2.0.3-win-x64.tar.bz2': 'https://github.com/k2-fsa/sherpa-onnx/releases/download/v2.0.3/sherpa-onnx-v2.0.3-win-x64-shared-MD-Release.tar.bz2',
    'vits-zh-aishell3.tar.bz2': 'https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-zh-aishell3.tar.bz2',
    'ggml-base.bin': 'https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin',
    'vits-melo-tts-zh_en.tar.bz2': 'https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-melo-tts-zh_en.tar.bz2',
}

def fetch(item):
    name, url = item
    path = args.directory / name
    if not path.exists():
        request = urllib.request.Request(url, headers={'User-Agent': 'WpsRecorderCourse/0.4'})
        with urllib.request.urlopen(request, timeout=90) as source, path.with_suffix(path.suffix + '.part').open('xb') as target:
            while chunk := source.read(1024 * 1024):
                target.write(chunk)
        path.with_suffix(path.suffix + '.part').rename(path)
    with path.open('rb') as source:
        checksum = hashlib.file_digest(source, 'sha256').hexdigest()
    result = {'name': name, 'url': url, 'size': path.stat().st_size, 'sha256': checksum}
    if result != pins[name]:
        raise ValueError('Dependency differs from the reviewed pin: ' + name)
    print(json.dumps(result), flush=True)
    return result

with ThreadPoolExecutor(max_workers=3) as pool:
    results = list(pool.map(fetch, assets.items()))
(args.directory / 'manifest.json').write_text(json.dumps(results, indent=2), encoding='utf-8')
if args.extract:
    for name, folder in [('whisper-v1.7.6-x64.zip', 'whisper'), ('sherpa-onnx-v2.0.3-win-x64.tar.bz2', 'sherpa'),
                         ('vits-zh-aishell3.tar.bz2', 'tts'), ('vits-melo-tts-zh_en.tar.bz2', 'melo')]:
        destination = (args.directory / folder).resolve()
        destination.mkdir(exist_ok=True)
        if name.endswith('.zip'):
            with zipfile.ZipFile(args.directory / name) as archive:
                for item in archive.infolist():
                    if not (destination / item.filename).resolve().is_relative_to(destination):
                        raise ValueError('Archive escapes destination')
                    if (item.external_attr >> 16) & 0o170000 == 0o120000:
                        raise ValueError('Archive contains a link')
                archive.extractall(destination)
        else:
            with tarfile.open(args.directory / name, 'r:bz2') as archive:
                archive.extractall(destination, filter='data')
        print('Extracted ' + folder, flush=True)
