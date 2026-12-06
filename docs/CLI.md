# 命令行使用与状态约定（0.6.3）

程序名 wpsrecorder_cli.exe。当前开发产物在 D:/金山/recorder-build-audio/bin/Release。
程序、FFmpeg DLL、Qt Core/Network DLL 和它们的依赖保持在同一目录。

## 命令

```powershell
.\wpsrecorder_cli.exe --version
.\wpsrecorder_cli.exe --record --duration 10 --output 'D:\录制\定时.mp4' --res 1920x1080 --fps 30 --bitrate 6000 --audio mix
.\wpsrecorder_cli.exe --start --output 'D:\录制\后台.mp4' --audio system
.\wpsrecorder_cli.exe --status
.\wpsrecorder_cli.exe --pause
.\wpsrecorder_cli.exe --resume
.\wpsrecorder_cli.exe --stop
```

每次选择一个命令。record 需要1–3600秒整数时长，表示剔除暂停后的有效录制时长。
start 为不设时限的后台录制，持续到 stop 或错误；不受 record 的3600秒参数上限限制。
start 与 record 均需输出路径。输出父目录须存在，目标和同名.part已存在时拒绝覆盖。
输出路径会先转为绝对路径，再传给工作进程，支持空格和中文。
默认1920×1080/30FPS/6000kbps/audio none；其他参数范围见ReadMe。

start 在第一帧已写入后返回JSON。record 也使用后台工作进程，调用命令等待最终结果，期间可从另一个终端查询状态或暂停/停止。
pause/resume 等录制线程确认状态后返回；暂停不增加视频帧、有效时长或音频样本。
stop 请求停止并等待编码器排空、MP4收尾、文件关闭和重命名，成功响应时文件已经存在。
worker 正常完成后约1秒退出；立即重新启动时，客户端会短暂等待上一进程退出。

无会话时status成功输出合法idle JSON；stop/pause/resume无会话时失败。
重复start失败，不影响正在录制的会话。并发状态命令覆盖未确认请求时，旧请求以superseded错误退出。
成功退出码0，失败非0。stdout只打印一行JSON（version/help除外），错误写stderr。

## status JSON

```json
{"state":"recording","duration_sec":12.0,"frames_written":360,"avg_fps":29.9,"mem_mb":120.0,"cpu_pct":5.2,"paused":false}
```

- state仅使用idle/recording，暂停期间state仍为recording，通过paused=true区分。
- duration_sec为已写入帧对应的媒体时长，暂停时冻结。
- frames_written为已送入编码器的帧数；最终成功报告意味着所有帧已完成封装，运行中不等同于磁盘已安全完成收尾。
- avg_fps使用帧数除以有效录制单调墙钟时长，不用媒体时长除法伪装配置帧率。
- mem_mb为录制工作进程当前WorkingSetSize/1024²，不是短生命周期控制客户端，也不是峰值。
- cpu_pct为工作进程CPU时间的采样差分，按逻辑处理器数量归一化；采样间隔至少200ms，短间隔查询复用上一测量。
- 额外包含pid、ready、done、token、output、audio等字段，供诊断和启动握手使用。
- 最终结果还包含音频样本、峰值、编码器、有效墙钟和会话总耗时等。

## IPC与错误

工作进程使用Qt本地命名管道，限定当前用户访问，名称按用户与Windows登录会话生成。
QLockFile保护单会话所有权，UUID区分并发启动；客户端只确认自己启动的worker。
启动超时或前台请求失败时，客户端持有的本次精确进程句柄用于回收worker，不按进程名广泛结束进程。
工作进程日志位于系统临时目录的 wpsrecorder-<token>.log。
自动测试可用 --stop --expected-token TOKEN；服务端在处理命令的同一次请求中核对token，不匹配则拒绝，避免核对后会话被替换的竞态。
启动流程最长等待约15秒；失败可能留下.part供排查，既有目标文件不被覆盖。

## 自动验证

- scripts/verifycontrol.py：真实后台启停、暂停冻结、恢复、暂停中停止、system音频时长、并发控制和并发启动。
- scripts/verify.py：定时录制、错误参数、中文路径、不覆盖文件和完整解码。
- 上述两项会真实录屏；CTest默认10项检查不采集桌面。


播放剪辑和全部六项进阶能力已接入；内部worker参数不是公开评测接口。
# 后期导出（2026-12-03）


支持MP4/MOV/AVI/FLV与纯音频WAV；进度写stderr、完成JSON写stdout；不覆盖已有文件。

## 离线字幕与旁白

```powershell
.\wpsrecorder_cli.exe --transcribe --project speech.json --output subtitles.srt
.\wpsrecorder_cli.exe --narrate --project narration.json --output narration.wav
```

speech.json：`{"source":"D:/录制/source.mp4","language":"zh"}`，语言支持zh/en/auto。输入必须含音轨，最长提取7200秒；没有识别到语音会报错。

narration.json：`{"text":"欢迎使用录屏工具","voice":"melo","speaker":0,"speed":1,"volume":1}`。aishell3音色编号0—173，melo仅0。语速0.5—2、音量0—2，每次1—1000字。输出为48kHz立体声PCM WAV。

后期项目可加`subtitle_file`、`subtitle_source`（字幕所属源文件），以及`narration_file`、`original_gain`、`narration_gain`、`narration_offset_sec`。字幕随裁剪/拆分/顺序重排映射；旁白偏移以最终成片秒数计算。各段按输出FPS取最近整数帧，片段边界最多半帧量化差；视频、音频和字幕使用同一段长度。

所有后期命令阻塞到该任务完成，GUI内部使用同一异步任务。成功stdout打印一行JSON，失败非0，不覆盖已有输出；缺工具/模型会返回可定位错误。完整包已包含工具和模型。

