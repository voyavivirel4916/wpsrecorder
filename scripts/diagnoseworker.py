"""Run an isolated dynamic fixture and worker directly to retain native exit codes."""
import argparse
import json
from pathlib import Path
import subprocess
import time
import uuid
import ctypes
import struct

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True, type=Path)
parser.add_argument('--directory', required=True, type=Path)
parser.add_argument('--debug', action='store_true')
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
for attempt in range(5):
    fixture = subprocess.Popen([str(args.exe.with_name('recorder_capture_fixture.exe')), '--dynamic'])
    try:
        for _ in range(30):
            result = subprocess.run([str(args.exe), '--list-windows'], capture_output=True, check=True)
            targets = [w for w in json.loads(result.stdout)['windows'] if w['title'] == 'Recorder capture fixture']
            if targets:
                break
            time.sleep(.1)
        assert len(targets) == 1
        command = [str(args.exe), '--worker', '--session-token', str(uuid.uuid4()),
                                 '--record', '--duration', '9', '--res', '640x360', '--window-handle', targets[0]['handle'],
                                 '--output', str(args.directory / f'worker-{attempt}.mp4')]
        process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   creationflags=2 if args.debug else 0)
        if args.debug:
            kernel = ctypes.WinDLL('kernel32', use_last_error=True)
            kernel.WaitForDebugEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
            kernel.ContinueDebugEvent.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]
            kernel.GetFinalPathNameByHandleW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32]
            kernel.CloseHandle.argtypes = [ctypes.c_void_p]
            modules = {}
            started = time.monotonic()
            while time.monotonic() - started < 25:
                event = ctypes.create_string_buffer(176)
                if not kernel.WaitForDebugEvent(event, 1000):
                    continue
                code, pid, tid = struct.unpack_from('III', event.raw)
                status = 0x10002
                if code in (3, 6):
                    handle = struct.unpack_from('Q', event.raw, 16)[0]
                    base = struct.unpack_from('Q', event.raw, 40 if code == 3 else 24)[0]
                    name = ctypes.create_unicode_buffer(2048)
                    kernel.GetFinalPathNameByHandleW(handle, name, len(name), 0)
                    modules[base] = name.value or str(args.exe)
                    if handle:
                        kernel.CloseHandle(handle)
                if code == 1:
                    error = struct.unpack_from('I', event.raw, 16)[0]
                    address = struct.unpack_from('Q', event.raw, 32)[0]
                    first = struct.unpack_from('I', event.raw, 168)[0]
                    if error != 0x80000003:
                        status = 0x80010001
                    if not first:
                        base = max((base for base in modules if base <= address), default=0)
                        print(json.dumps({'exception': hex(error), 'address': hex(address),
                                          'module': modules.get(base), 'offset': hex(address - base)}), flush=True)
                kernel.ContinueDebugEvent(pid, tid, status)
                if code == 5:
                    break
        stdout, stderr = process.communicate(timeout=20)
        (args.directory / f'worker-{attempt}.log').write_bytes(stderr)
        print(json.dumps({'attempt': attempt, 'exit_code': process.returncode,
                          'native_code': hex(process.returncode & 0xffffffff),
                          'stderr': stderr.decode('utf-8', 'replace')}), flush=True)
        assert process.returncode == 0
    finally:
        if fixture.poll() is None:
            fixture.terminate()
        fixture.wait(timeout=5)
