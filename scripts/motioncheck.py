"""Visible, deterministic motion fixture plus process-memory evidence."""
import argparse
import ctypes
from ctypes import wintypes
import json
from pathlib import Path
import subprocess
import time
import tkinter as tk

parser = argparse.ArgumentParser()
parser.add_argument('--exe', required=True)
parser.add_argument('--output', required=True, type=Path)
parser.add_argument('--duration', type=int, default=10)
parser.add_argument('--res', default='1920x1080')
args = parser.parse_args()
args.output.parent.mkdir(parents=True, exist_ok=True)
root = tk.Tk()
root.title('Recorder motion verification - moving bar and counter')
root.geometry('900x500+50+50')
canvas = tk.Canvas(root, bg='#101820', highlightthickness=0)
canvas.pack(fill='both', expand=True)
bar = canvas.create_rectangle(0, 80, 80, 380, fill='#ffb000', outline='')
label = canvas.create_text(30, 35, anchor='w', fill='white', font=('Arial', 22), text='Starting')
started = time.monotonic()
stdout = args.output.with_suffix('.stdout.json').open('wb')
stderr = args.output.with_suffix('.stderr.log').open('wb')
process = None
samples = []
last_sample = 0.0

class Memory(ctypes.Structure):
    _fields_ = [('cb', wintypes.DWORD), ('PageFaultCount', wintypes.DWORD)] + [
        (name, ctypes.c_size_t) for name in ('PeakWorkingSetSize', 'WorkingSetSize',
        'QuotaPeakPagedPoolUsage', 'QuotaPagedPoolUsage', 'QuotaPeakNonPagedPoolUsage',
        'QuotaNonPagedPoolUsage', 'PagefileUsage', 'PeakPagefileUsage')]

def launch():
    global process
    process = subprocess.Popen([args.exe, '--record', '--duration', str(args.duration),
                                '--res', args.res, '--output', str(args.output)], stdout=stdout, stderr=stderr)

def tick():
    global last_sample
    elapsed = time.monotonic() - started
    left = int(elapsed * 180) % 800
    canvas.coords(bar, left, 80, left + 80, 380)
    canvas.itemconfigure(label, text=f'Wall clock: {elapsed:.2f} s | motion fixture')
    if process is not None:
        if elapsed - last_sample > 10:
            memory = Memory()
            memory.cb = ctypes.sizeof(memory)
            if ctypes.windll.psapi.GetProcessMemoryInfo(wintypes.HANDLE(int(process._handle)),
                                                        ctypes.byref(memory), memory.cb):
                samples.append({'wall_sec': elapsed, 'working_set_mb': memory.WorkingSetSize / 1048576})
            last_sample = elapsed
        if process.poll() is not None:
            stdout.close()
            stderr.close()
            evidence = {'exit_code': process.returncode, 'wall_total_sec': elapsed,
                        'memory_samples': samples, 'resolution': args.res, 'duration': args.duration}
            args.output.with_suffix('.process.json').write_text(json.dumps(evidence, indent=2), encoding='utf-8')
            print(json.dumps(evidence))
            root.destroy()
            return
    root.after(16, tick)

def close():
    # A manual close stops the test rather than falsely reporting completion.
    if process is not None and process.poll() is None:
        process.terminate()
        process.wait()
    root.destroy()

root.protocol('WM_DELETE_WINDOW', close)
root.after(500, launch)
root.after(16, tick)
root.mainloop()
