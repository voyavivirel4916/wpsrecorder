"""Check app-local imports and run extracted binaries without developer environment paths."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time
parser = argparse.ArgumentParser()
parser.add_argument('--directory', type=Path, required=True)
parser.add_argument('--dumpbin', type=Path, required=True)
parser.add_argument('--fixture', type=Path, required=True)
parser.add_argument('--evidence', type=Path, required=True)
args = parser.parse_args()
root = args.directory.resolve()
system = Path(os.environ['SystemRoot']) / 'System32'
missing = []
checked = 0
for binary in [*root.rglob('*.dll'), *root.rglob('*.exe')]:
    output = subprocess.run([str(args.dumpbin), '/dependents', str(binary)], capture_output=True, check=True).stdout.decode('utf-8', 'replace')
    for name in re.findall(r'^\s+([\w.\-]+\.dll)\s*$', output, re.M | re.I):
        if name.lower().startswith(('api-ms-', 'ext-ms-')):
            continue
        local_folders = (binary.parent,) if binary.relative_to(root).parts[0] == 'ai' else (binary.parent, root)
        folders = local_folders if name.lower().startswith(('vcruntime', 'msvcp', 'concrt')) else (*local_folders, system)
        if not any((folder / name).is_file() for folder in folders):
            missing.append([str(binary.relative_to(root)), name])
    checked += 1
assert not missing, missing
env = {key: value for key, value in os.environ.items() if not key.upper().startswith(('QT_', 'QML', 'FFMPEG', 'VCPKG'))}
env['PATH'] = str(system) + os.pathsep + os.environ['SystemRoot']
env['QT_QPA_PLATFORM'] = 'offscreen'
exe = root / 'wpsrecorder_cli.exe'
def command(*options):
    result = subprocess.run([str(exe), *map(str, options)], cwd=root, env=env, capture_output=True, timeout=60)
    assert result.returncode == 0, result.stderr.decode('utf-8', 'replace')
    return result.stdout
assert b'wpsrecorder_cli ' in command('--version')
assert json.loads(command('--status'))['state'] == 'idle'
gui = subprocess.Popen([str(root / 'wpsrecorder.exe')], cwd=root, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
try:
    time.sleep(2)
    assert gui.poll() is None, gui.communicate()
finally:
    if gui.poll() is None: gui.terminate(); gui.wait(timeout=10)
args.evidence.mkdir(parents=True, exist_ok=True)
# The fixture is a development-only child, not included in the submitted app.
fixture = subprocess.Popen([str(args.fixture)])
try:
    matches = []
    for _ in range(30):
        matches = [w for w in json.loads(command('--list-windows'))['windows'] if w['title'] == 'Recorder capture fixture']
        if matches: break
        time.sleep(.1)
    assert len(matches) == 1, matches
    output = args.evidence / 'standalone-window.mp4'
    report = json.loads(command('--record', '--duration', '3', '--window-handle', matches[0]['handle'], '--res', '640x360', '--audio', 'system', '--output', output))
    assert report['frames_written'] == 90
    subprocess.run([str(root / 'ffmpeg.exe'), '-v', 'error', '-i', str(output), '-f', 'null', '-'], cwd=root, env=env, check=True, timeout=30)
finally:
    fixture.terminate(); fixture.wait(timeout=10)
result = {'result': 'PASS', 'binaries_checked': checked, 'developer_path_removed': True,
          'gui_startup': 'offscreen process remained running', 'recording': report,
          'limitation': 'Same Windows machine; not a clean-OS VM or second-machine test'}
(args.evidence / 'standalone.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
print(json.dumps(result))
