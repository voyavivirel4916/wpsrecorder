"""Record an isolated animated teaching scene, then add local neural narration/captions.
No user documents, desktop contents or camera image enter the sample.
"""
import argparse
import json
from pathlib import Path
import subprocess
import time
import tkinter as tk

parser = argparse.ArgumentParser()
parser.add_argument('--exe', type=Path, required=True)
parser.add_argument('--directory', type=Path, required=True)
args = parser.parse_args()
args.directory.mkdir(parents=True, exist_ok=True)
source = args.directory / 'captured-scene.mp4'
assert not source.exists()
def command(*options):
    result = subprocess.run([str(args.exe), *map(str, options)], capture_output=True, timeout=180)
    assert result.returncode == 0, result.stderr.decode('utf-8', 'replace')
    return json.loads(result.stdout)
assert 'token' not in command('--status')
root = tk.Tk()
root.title('WPS Recorder isolated showcase')
root.geometry('1100x650+70+70')
canvas = tk.Canvas(root, background='#101a28', highlightthickness=0)
canvas.pack(fill='both', expand=True)
started = time.monotonic()
process = None
log = (args.directory / 'capture.json').open('wb')
errors = (args.directory / 'capture.stderr.log').open('wb')
def launch():
    global process
    matches = [w for w in command('--list-windows')['windows'] if w['title'] == 'WPS Recorder isolated showcase']
    assert len(matches) == 1, matches
    process = subprocess.Popen([str(args.exe), '--record', '--duration', '30', '--window-handle', matches[0]['handle'],
                                '--res', '1280x720', '--fps', '30', '--output', str(source)], stdout=log, stderr=errors)
def tick():
    elapsed = time.monotonic() - started
    width, height = canvas.winfo_width(), canvas.winfo_height()
    canvas.delete('all')
    sx, sy = width / 1100, height / 650
    def text(x, y, content, size=18, fill='#dce8f4'):
        canvas.create_text(x*sx, y*sy, text=content, anchor='w', fill=fill, font=('Microsoft YaHei UI', int(size*min(sx,sy))))
    text(55, 55, 'WPS RECORDER', 14, '#56d6c2')
    text(55, 105, '把屏幕里的思路，完整记录下来', 30)
    text(55, 153, 'C++17  /  Qt  /  FFmpeg       真实窗口采集 · 30 FPS', 15, '#90a4bc')
    stages = [('采集', 'WGC + WASAPI'), ('处理', '标注 / 画中画'), ('编码', 'H.264 + AAC'), ('封装', 'MP4 / MOV')]
    for index, (name, tech) in enumerate(stages):
        left = 55 + index * 255
        active = int(elapsed / 2) % 4 == index
        canvas.create_rectangle(left*sx, 210*sy, (left+225)*sx, 340*sy, fill='#163a42' if active else '#1c2b3e', outline='#56d6c2' if active else '#32445a', width=2)
        text(left+20, 245, name, 22, '#56d6c2' if active else '#dce8f4')
        text(left+20, 297, tech, 14, '#9bb0c7')
    messages = [('录制与控制', '全屏 / 窗口 / 区域 · 暂停继续 · 倒计时 · 截图'),
                ('讲解与表达', '画笔 / 高亮 / 箭头 · 点击提示 · 可拖动画中画'),
                ('后期与AI', '裁剪 / 拆分 / 合并 · 离线字幕编辑 · 中文旁白混音')]
    title, detail = messages[min(2, int(elapsed / 10))]
    text(55, 405, title, 24)
    text(55, 455, detail, 17, '#a9bbcf')
    canvas.create_line(55*sx, 505*sy, 1040*sx, 505*sy, fill='#32445a', width=2)
    pos = 55 + (elapsed * 75) % 985
    canvas.create_oval((pos-6)*sx, 499*sy, (pos+6)*sx, 511*sy, fill='#56d6c2', outline='')
    text(55, 555, '独立核心链路 · 有界缓冲 · 统一时间轴 · 失败可追踪', 16, '#90a4bc')
    text(55, 600, f'本演示仅录制自有场景，无私人桌面内容        {elapsed:05.1f} s', 13, '#687f98')
    if process is not None and process.poll() is not None:
        root.destroy()
        return
    root.after(33, tick)
root.after(500, launch)
root.after(0, tick)
try:
    root.mainloop()
finally:
    log.close(); errors.close()
assert process is not None and process.wait(timeout=45) == 0 and source.is_file(), 'Sample recording did not finish'
project = args.directory / 'speech.json'
voice = args.directory / 'narration.wav'
project.write_text(json.dumps({'text': '这是我用C加加、Qt和FFmpeg实现的屏幕录制工具。画面通过Windows图形采集接口获取，声音使用统一时间轴对齐。录制支持暂停、截图和区域选择，讲解时可以标注重点、加入摄像头画中画。后期可以裁剪、拆分和合并，并在本机生成字幕和中文旁白。', 'voice': 'melo', 'speed': 1.05, 'volume': 1}), encoding='utf-8')
command('--narrate', '--project', project, '--output', voice)
project.write_text(json.dumps({'source': str(voice), 'language': 'zh'}), encoding='utf-8')
captions = args.directory / 'captions.srt'
command('--transcribe', '--project', project, '--output', captions)
captions.rename(args.directory / 'captions.raw.srt')
# This authored demo has a known transcript. Keep raw ASR separately and use reviewed text.
lines = [(0,4480,'这是我用C++、Qt和FFmpeg实现的屏幕录制工具。'),
         (4480,7120,'画面通过Windows图形采集接口获取，'),
         (7120,9120,'声音使用统一时间轴对齐。'),
         (9120,11640,'录制支持暂停、截图和区域选择，'),
         (11640,14960,'讲解时可以标注重点，加入摄像头画中画。'),
         (14960,17160,'后期可以裁剪、拆分和合并，'),
         (17160,19560,'并在本机生成字幕和中文旁白。')]
def stamp(milliseconds):
    return f'{milliseconds//3600000:02}:{milliseconds//60000%60:02}:{milliseconds//1000%60:02},{milliseconds%1000:03}'
captions.write_text(''.join(f'{i}\n{stamp(first)} --> {stamp(last)}\n{text}\n\n' for i,(first,last,text) in enumerate(lines,1)), encoding='utf-8')
project.write_text(json.dumps({'segments': [{'source': str(source), 'in_sec': 0, 'out_sec': 30}], 'width': 1280, 'height': 720,
                               'fps': 30, 'subtitle_file': str(captions), 'subtitle_source': str(source), 'narration_file': str(voice),
                               'narration_gain': .8, 'original_gain': 0}), encoding='utf-8')
command('--export', '--project', project, '--output', args.directory / 'wpsrecorder-demo.mp4')
print('PASS: 30-second real window recording with offline neural narration and burned captions')
