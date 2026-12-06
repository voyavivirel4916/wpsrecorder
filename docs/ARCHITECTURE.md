# 架构与关键取舍（0.6.3）

## 模块图

```mermaid
flowchart LR
    GUI[Qt GUI] --> IPC[本地控制服务]
    CLI[CLI] --> IPC
    IPC --> S[录制会话 / 单调时间轴]
    WGC[WGC / D3D11] --> F[最新不可变 BGRA 帧]
    F --> O[标注 / 点击 / 摄像头合成]
    O --> V[缩放 / YUV420P / H264]
    A[WASAPI 麦克风 + 系统声] --> M[QPC 对齐 / 混音 / AAC]
    V --> MP4[MP4 封装与原子发布]
    M --> MP4
    S --> V
    S --> M
    MP4 --> P[Qt 播放与区间编辑]
    P --> E[异步导出 / FFmpeg]
    W[本地 Whisper / SRT] --> P
    T[本地神经网络旁白] --> E
```

`gui/mainwindow`管理录制；`cli/service`拥有worker和IPC；`core/session`协调时钟、暂停与退出；`capture`与`audio`隔离Windows采集；`encoding`拥有FFmpeg编码器及容器；`overlay`合成录制与截图；`gui/studiowindow`管理播放与剪辑；`media/exportjob`管理探测/过滤/封装子任务；`media/inferencejob`拥有Whisper/Sherpa工具进程。

## 资源边界

悬浮条和绘制/摄像头预览通过WDA_EXCLUDEFROMCAPTURE排除采集，最终像素由worker合成，避免重复叠加并支持窗口录制。坐标归一化，目标窗口移动缩放时重新映射；状态原子保存，最多1MiB，256条笔迹/10000点，摄像头缓存320×180，合成不会修改采集线程交接的帧。

后期与推理均异步使用QProcess，拥有子进程、超时、取消和临时目录。AI结果复制到Studio自有目录，避免编辑窗口关闭导致素材失效。析构先销毁工具与播放器，再删除临时文件。导出先验证输入，生成.part，再探测有效音视频流和时长后发布，不覆盖既有文件。

各剪辑段量化到整数输出帧，音频补齐到相同长度，字幕求交后按相同段长度累计偏移。字幕烧录使用临时工作目录的相对SRT路径，避开Windows路径中冒号、反斜杠及中文的滤镜转义问题。旁白偏移属于导出视频时间，混音后限幅并保持视频总时长。

## 调用链

cli/main.cpp（Qt 参数解析）→ core/session.cpp（会话）→ capture/screencapture.cpp（采集线程）
→ 容量一的最新帧交接 → encoding/videowriter.cpp（缩放、像素转换、编码、封装）。

录制核心不依赖窗口界面。RecordControlled和RECControl提供会话控制，工作线程持有会话，Qt本地服务接收启停、暂停、恢复与查询。
Record仍作为同步兼容包装保留，CLI定时和后台模式均通过同一个工作进程控制；GUI复用该服务接口。详见CLI.md。

## 采集与线程

Windows Graphics Capture 的 CreateForMonitor 选择主显示器；CreateFreeThreaded 避免依赖 Qt 消息线程的 DispatcherQueue。D3D11 把 GPU 纹理复制到可读 staging texture，按实际 RowPitch 拷贝为拥有像素内存的 RECFrame。

WinRT 在采集线程初始化并在同一线程释放；采集池、会话、D3D 对象均由适配层拥有。背景线程发生异常会将 exception_ptr 交给录制线程，所有退出路径都请求停止并 join，不 detach。

交接区只有一个 shared_ptr 指向最新完整帧。编码线程拿到的帧不再修改；采集端发布新帧时可以替换交接区中的旧帧。覆盖计数表示被更新画面替代的交接帧，不代表文件帧损坏。该设计偏重低延迟，不是“每一份采集回调都必须保存”。

轮询频率高于输出频率，避免反复错过新帧到达。录制期间请求 1ms 定时精度并在结束时成对恢复。
采集支持主显示器、指定窗口、单显示器内物理矩形三种目标。窗口尺寸改变时释放旧帧并重建帧池与staging纹理，编码输出尺寸固定；窗口移动由WGC跟随，关闭或最小化则自动停止并保存。显示器尺寸变化仍明确失败并要求重新选择；不支持跨显示器矩形或设备丢失自动恢复。

## 时间轴与指标

首次有效画面和编码器就绪后建立 steady_clock 起点。第 n 帧的目标时刻是 n/FPS，PTS=n，编码器 time_base=1/FPS。静态屏幕或暂时无新画面时复用上次有效像素。

frames_written 是实际送入并最终完成封装的输出帧数，capture_frames 是取得并复制的采集帧，reused_frames 是输出时复用相同序列号的帧数。重复画面在静止桌面属于合理结果，必须配合运动测试判断流畅度。

avg_fps = frames_written / 实际录制墙钟时长。wall_total_sec 另包含初始化和收尾；不能把文件声明帧率当作真实采集帧率。
编码若落后时间轴超过 1 秒，显式失败并保留 .part，要求降低参数，不继续压缩墙钟时间以伪造成功。
capture_ms_avg 仅统计成功取得新帧的读取和拷贝开销，不包含空轮询与休眠；convert_encode_mux_ms_avg 包含图像转换与送入/取包/写盘。
peak_mem_mb 是 Windows PeakWorkingSetSize/1024²，覆盖进程生命周期；与 --status 的当前内存口径不同。

## 编码与输出

按源宽高比计算偶数缩放尺寸，居中放入 YUV420P 目标帧，其余为黑边。OpenH264 编码器固定最多四线程、无 B 帧，文件封装通过 FFmpeg 库直接完成，没有调用 ffmpeg.exe 进行核心录屏。

编码采用 send/receive 循环；输出前把时间戳从编码器 time_base 转到 stream time_base。结束发送空帧排空编码器、写文件尾、关闭文件再重命名。

输出路径经 Qt 转宽字符文件系统路径，再转 UTF-8 交给 FFmpeg。临时文件通过 Windows CREATE_NEW 预留，既有目标和 .part 都拒绝覆盖。失败时可能留下 .part 供诊断；当前不具备崩溃恢复、断电恢复和磁盘耗尽后的成品修复能力。

## 工程规则

自有代码使用 C++17、显式 std::、RAII、非成员函数 PascalCase 和 m_ 成员命名。Windows/FFmpeg 句柄仅在适配层拥有；第三方头文件不改风格。

## 官方接口依据

- https://learn.microsoft.com/en-us/windows/win32/api/windows.graphics.capture.interop/nf-windows-graphics-capture-interop-igraphicscaptureiteminterop-createformonitor
- https://learn.microsoft.com/en-us/uwp/api/windows.graphics.capture.direct3d11captureframepool.createfreethreaded

## 测试结果与适用范围

Release和Debug各10项自动测试通过，覆盖参数、编码像素、合成音频、设置、剪辑、叠加、字幕与混音。主屏动态录制600秒18000帧；混合音源录制600.233秒18007帧，系统测试音与闪屏最大偏差30ms。字幕导出通过32段非整帧切点的累计偏移检查。

分发测试覆盖84个二进制依赖、移除开发路径后启动/录制/离线推理、安装器中文目录解包、文件校验和禁止覆盖。真人麦克风声学延迟与另一台干净Windows未完成实测，以上结果不能代替这两项验证。

媒体后端在程序启动及首次设备枚举之前统一配置。Qt会在首次多媒体调用时缓存服务选择，因此只在打开播放器时设置偏好不足以保证主程序使用WMF；摄像头先初始化再播放的流程单独进行回归验证。
