# 构建、运行与复现

## 依赖

VS2022/MSVC x64、C++17、Windows SDK 10.0.26100.0、CMake 3.28.1；Qt 5.15.11 Core/Gui/Network/Widgets/Multimedia/MultimediaWidgets/Test；FFmpeg 8.1 shared LGPL 开发包，需含 OpenH264、AAC、libass、ffmpeg.exe、ffprobe.exe。固定身份见 DEPENDENCIES.json。Python 3.13只用于开发脚本，交付运行无需Python。

```powershell
$cmake = 'D:/Tools/cmake-3.28.1-windows-x86_64/bin/cmake.exe'
& $cmake -S 'D:/金山/maruoxi-upload/ClassExamProject/wpsrecorder' -B 'D:/金山/recorder-build-audio' -G 'Visual Studio 17 2022' -A x64 -T host=x64 '-DFFMPEG_ROOT=D:/金山/recorder-learning/deps/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1' '-DCMAKE_PREFIX_PATH=D:/金山/practice/thirdparty_install/vcpkg/installed/x64-windows/share/cmake' '-DQT_RUNTIME_DIR=D:/金山/practice/thirdparty_install/vcpkg/installed/x64-windows/bin' '-DREC_AI_ROOT=D:/金山/recorder-ai-deps'
& $cmake --build 'D:/金山/recorder-build-audio' --config Release --parallel 3
& 'D:/Tools/cmake-3.28.1-windows-x86_64/bin/ctest.exe' --test-dir 'D:/金山/recorder-build-audio' -C Release --output-on-failure
```

Debug用同一目录，配置改为Debug。scripts/build.ps1封装以上流程；构建目录放在仓库外。成品在bin/Release/，DLL与两个EXE同目录，platforms/mediaservice/audio是Qt插件。

## 离线模型

`python scripts/fetchai.py --directory 仓库外目录 --extract` 从官方发布页下载并解包，记录SHA256。固定实际包见AI-DEPENDENCIES.json，下载后须核对该清单，不能仅凭可变URL判断版本。

Whisper.cpp v1.7.6 + multilingual base提供中文识别，Sherpa-ONNX v2.0.3运行Melo中英模型与AISHELL3多音色模型。REC_AI_ROOT指向解包根目录，构建复制到ai/{whisper,sherpa,melo,aishell3}。Melo上游包中的model.int8.onnx是Git-LFS指针，程序使用完整model.onnx。缺模型时任务明确失败并清理未发布输出，不上传音频或暗中改用在线服务。

Whisper中文结果需校对；Melo为一套中英声音，AISHELL3编号0—173，原始音质较低。旁白每次限制1000字，语速0.5—2、导出增益0—2；监听音量独立。

## 显式验收与打包

播放器原生回归：`python scripts/verifyplayback.py --exe 构建目录/bin/Release/recorder_studio_test.exe --ffmpeg-bin FFmpeg目录/bin`。该检查生成自有H264/AAC素材，在先初始化摄像头设备列表后验证加载、字幕入口和播放控制；需要可用桌面，不采集屏幕。也可通过`--source 文件路径`只读验证已有录制文件。

默认CTest不采集桌面。verifycontrol.py、verifytargets.py、verifyoverlays.py、verifysync.py、verifyai.py各自提供--help；实际录制测试需要解锁桌面，不要与其他会话并行。verifysync.py --duration 600 --audio mix --windowed使用独立测试窗口，只测系统测试音与闪屏，不替代麦克风声学延迟测量。

package.py接收Release目录、Qt根目录、VC143 CRT目录、真实样片和仓库外输出目录，生成标准mrx.zip、解压目录和WpsRecorder-Setup.exe。完整包内含全部模型，运行无需联网。

可选安装器为.NET Framework 4.5+自解压辅助程序，不参与C++录制链路；Windows10/11自带该运行环境。构建使用系统csc.exe，解包逐文件校验SHA256、拒绝已有目标、失败清理本次临时目录。verifypackage.py验证中文目录、哈希、不覆盖和清理。安装不修改注册表，卸载时关闭程序并删除安装目录。
