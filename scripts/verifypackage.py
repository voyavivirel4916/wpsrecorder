"""Exercise the same embedded-payload extractor used by the installer UI."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile
parser = argparse.ArgumentParser()
parser.add_argument('--installer', type=Path, required=True)
args = parser.parse_args()
assert args.installer.is_file(), 'Installer has not been built'
with tempfile.TemporaryDirectory(prefix='recorder-install-') as folder:
    target = Path(folder) / '中文安装目录'
    result = subprocess.run([str(args.installer), '--extract', str(target)], capture_output=True, timeout=180)
    assert result.returncode == 0, result.stderr
    for line in (target / 'SHA256SUMS.txt').read_text(encoding='utf-8').splitlines():
        expected, name = line.split('\t')
        with (target / name).open('rb') as file:
            assert hashlib.file_digest(file, 'sha256').hexdigest() == expected, name
    existing = (target / 'wpsrecorder_cli.exe').read_bytes()
    again = subprocess.run([str(args.installer), '--extract', str(target)], capture_output=True, timeout=30)
    assert again.returncode != 0 and existing == (target / 'wpsrecorder_cli.exe').read_bytes(), 'Installer overwrote an existing destination'
    assert not list(Path(folder).glob('*.install-*')), 'Failed extraction left staging data'
    print('PASS: Unicode extraction, every payload hash, no-overwrite and cleanup')
