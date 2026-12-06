# WPS Recorder 0.6.3

本项目是我在企业课程中完成的 Windows 桌面录制与讲解工具，C++17 / Qt 5.15.11 / FFmpeg 8.1。基础模块与六项选做均已实现：录制、音频、控制、剪辑、标注、摄像头、离线字幕和神经网络旁白。

核心直接调用 WGC、WASAPI 和 FFmpeg 库，自己完成画面采集→像素处理→编码→封装，没有套用现成录屏软件或一键录屏封装。FFmpeg 命令行用于后期处理与摄像头解码。

## 使用

绿色包解压后，打开 `exe_cli/wpsrecorder.exe`。保留旁边的 DLL、插件、`ai/` 和 `ui_zh_CN.json`。运行无需 Qt 开发环境、Visual Studio、Python 或单独安装 FFmpeg。

- 录制页选择全屏、窗口或区域，设置分辨率/FPS/码率及音源，可使用倒计时、暂停、截图和文件定位。
- “画笔标注”与“摄像头画中画”分别提供画笔、高亮、橡皮、矩形、箭头、点击效果与摄像头画中画，画中画可移动缩放，也可使用本地视频。
- “预览与剪辑”提供播放/暂停、进度、音量、倍速、全屏、裁剪、拆分、排序合并及 MP4/MOV/AVI/FLV/WAV 导出。
- 剪辑页“字幕与配音”：离线识别→修正时间和文字→导出 SRT/应用预览；输入旁白→选择音色/语速→生成/预听→设置混音→导出。字幕随剪辑区间重新对齐。
- 悬浮条提供暂停、继续、截图、停止与计时；主界面可在停止后重置计时，保留已保存文件。

```powershell
.\wpsrecorder_cli.exe --version
.\wpsrecorder_cli.exe --record --duration 10 --output 'D:\录制\示例.mp4' --audio mix
.\wpsrecorder_cli.exe --start --output 'D:\录制\后台.mp4'
.\wpsrecorder_cli.exe --status
.\wpsrecorder_cli.exe --stop
```

默认 1920×1080 / 30 FPS / 6000 kbps / 无声。输出目录须存在，既有文件拒绝覆盖。命令及后处理 JSON 见 [CLI.md](docs/CLI.md)。

## 构建与交付

使用 VS2022 C++ 工具链、Windows SDK、CMake 3.20+ 和 x64 Qt/FFmpeg 开发包。具体命令与模型部署见 [BUILD-RUN.md](docs/BUILD-RUN.md)。首选入口为根目录 CMakeLists.txt；题面指定的 docs/CMakeLists.txt 也可用。

`scripts/build.ps1` 接收 FFmpegRoot、QtRoot、BuildDirectory、AiRoot 和 CMake 路径。输出在构建目录 bin/Release，正式 EXE 为 wpsrecorder.exe 和 wpsrecorder_cli.exe。模型、视频和二进制不提交 Git；完整绿色 ZIP 与可选安装器单独交付。

## 设计与复现文档

- [架构与设计取舍](docs/ARCHITECTURE.md)
- [构建与运行](docs/BUILD-RUN.md)
- [命令行接口](docs/CLI.md)
- [启动试用](docs/QUICKSTART.md)

默认 CTest 的 10 项检查不录制用户桌面，覆盖参数、视频/音频编码、设置、剪辑、标注、字幕与混音。真实采集、控制、摄像头、长时同步和 AI 有单独的显式验收。

本机十分钟主屏动态录制和十分钟混合音源测试通过。当前麦克风静音，真实人声延迟没有有效输入可测；双路时间戳与合成音频测试已覆盖。没有另一台干净 Windows，分发检查采用依赖核对和移除开发路径后运行，不能等同于跨机器验证。

目标 Windows 10 2004+ / Windows 11 x64、交互式桌面、D3D11。不支持锁屏录制、跨显示器矩形、设备丢失自动恢复或断电后的 MP4 修复。窗口移动缩放跟随，关闭/最小化自动保存；输出尺寸保持设置值。自动字幕仍需核对。
