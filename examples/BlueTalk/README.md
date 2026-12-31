# BlueTalk · 全身小蓝语音对话

[打开 BlueTalk.ino](BlueTalk.ino) · [返回示例列表](../../README.md#demo)

小蓝站在深圳 Maker Faire 展位前。她根据小智返回的表情切换动作，用扬声器正在播放的 PCM 驱动口型。麦克风录音、Opus 编解码和本地唤醒在板上完成，语音识别和生成回复依赖小智在线服务。

> NICE GFX Avatar 库可商用，本示例中的**全身小蓝形象不可商用**。详见[商用说明](../../README.md#商用说明)。

![全身小蓝与深圳 Maker Faire 展台，左侧是 Makey，右侧是 aily Project](preview.png)

上图展示展会场景。1.4.3 待机时右上角还有「语音设置」。

## 适用硬件

- ESP32-P4X + ESP32-C5，P4 后期芯片版本（postv3），16 MB Flash、32 MB PSRAM，ST7102 4.3 英寸 800×480 触摸屏和 ES8311。
- C5 需预装 ESP-Hosted 3.0.2 SDIO 固件。调试开关 S1 拨到 P4。示例不会给 C5 烧录固件。
- 使用 [partitions.csv](partitions.csv) 对应的 分区布局，启动槽为 `app0`。请先确认板型和启动槽。脚本检查分区表，不切换启动槽。
- 屏幕预设为 `P4xSt7102ScaledPresentation`。在 640×384 画布上以 0.8 倍大小绘制小蓝，再由 P4 缩放显示。其他屏板需要适配显示、触摸、音频和无线接口。

## 编译

保留完整的 `nice_gfx_avatar` 目录。本例共享 [FullBody 的动作和模型数据](../FullBody/src/model/fullbody/) 与 [显示时序](../shared/PresentationTiming.h)，并在 [BlueFullBody.h](src/model/BlueFullBody.h) 中实现双核背景恢复和动态分区绘制。

依赖如下。

| 依赖 | 验证版本和用途 |
| --- | --- |
| Arduino CLI 和 Arduino-ESP32 | 使用 Arduino IDE 2 附带的 CLI 或 PATH 中的 `arduino-cli`。需要 4.0.0 P4 SDK，基于 ESP-IDF 6.1.1 |
| NICE_GFX | 1.0.0，须有 P4X ST7102 和 RGB565 P4 内存接口 |
| ArduinoJson | 7.4.3 |
| xiaozhi-arduino | 2.7.1，需有 `processingStacksInPsram` 和 `prefer_psram_payloads`，保留该库的 `extras/arduino-libraries`，其中提供 EspressifEs8311 和 ESP32-P4 版 EspressifOpus |
| 随示例提供 | `extras/ArduinoWebsockets` 为 0.5.4 的超时调整版，`board` 提供 C5 主机驱动、中文唤醒模型和许可文件 |

在 Windows PowerShell 进入本目录运行以下命令。

```powershell
.\build.ps1
```

脚本按相邻目录查找 NICE_GFX 和小智库，读取 Arduino 数据目录，优先使用 `ARDUINO_DIRECTORIES_DATA`。可以显式指定路径，例如本机配置如下。

```powershell
.\build.ps1 -DataRoot 'E:\temp\p4-ab-sdk4' -NiceRoot 'E:\nice_gfx\nice_gfx' -XiaozhiRoot 'E:\xiaozhi\xiaozhi-arduino'
```

`-JsonRoot` 指向 ArduinoJson 库根目录，`-Cli` 可指定 CLI 程序路径。默认输出为 `$env:TEMP\nice-gfx-avatar\BlueTalk\BlueTalk.bin`，编译过程不会上传。若指定 `-BuildRoot`，烧录时传入相同目录。

**请使用 [build.ps1](build.ps1) 构建。** 默认 SDK 面向 C6。脚本限定 P4 目标，只为本次链接替换 ESP-Hosted 主机库，保留系统 SDK。随附库基于 ESP-Hosted 2.13.1，使用 20 MHz SDIO 和 GPIO54，包含 [C5 3.0.2 聚合帧适配](board/sdio-3.0.2.patch) 和 [目标配置](board/target-c5.h)，已移除调试符号。

## 烧录与唤醒模型

在已有相同分区表且从 `app0` 启动的板上，将下方的串口号替换为实际 P4 调试口。脚本需要 esptool 5.3.1，可用 `-Tool` 指定路径。

```powershell
.\flash.ps1 -Port COM36
```

默认只写入 `0x10000` 处的应用，不写入模型、分区表、NVS、备用程序或 C5。分区表不匹配会停止。不要使用 IDE 的默认上传方式覆盖原厂分区。

**可选的本地唤醒模型占用 FFat 分区内部空间。** 仅在确定该板不使用 FFat 且目标区为空时，首次安装才运行下列命令。已安装模型的板子可跳过。

```powershell
.\flash.ps1 -Port COM36 -InstallWakeModel
```

脚本校验模型和目标区，遇到已有的非模型数据会停止。模型从 `0xC20000` 开始，占 2,681,351 字节。这段空间未在 FAT 文件系统内保留，安装后不要挂载、格式化或写入 FFat。未装模型或校验失败时仍可轻触对话。

## 第一次对话

1. 点左上角 Wi-Fi 状态，选热点、输入密码，点「连接」。取得 IP 后配置保存在本机 NVS。若出现激活码，在小智官方服务完成绑定。
2. 显示「小蓝在线」后，轻触小蓝或说「小蓝小蓝」。看到「我在听」再提问。待机时只做本地识别，唤醒或触屏启动会话后语音会传给小智官方服务。
3. 默认半双工，回复结束后继续听。播放期间轻触可打断，长按约 1 秒结束整个会话。左下角滑条调节音量，首次默认 60%，后续恢复用户保存的音量。
4. 待机时点右上角「语音设置」，可关闭语音唤醒，或输入 3 至 8 个用空格分隔的无声调小写拼音音节，例如 `xiao lan xiao lan`。保存后重启。全双工为可选实验功能，1.4.3 的实机对话验证使用半双工。

## 阅读代码与排查

| 文件 | 关注点 |
| --- | --- |
| [Robot.h](Robot.h) | 启动、触控、对话状态、表情事件和串口诊断 |
| [View.h](View.h) 和 [MakerFaire.h](MakerFaire.h) | 角色位置、地面阴影、状态显示和 RGB565 展会插画 |
| [Sound.h](Sound.h) | ES8311 接线、录音与播放、口型同步、音量和 PSRAM |
| [VoiceFrontEnd.h](VoiceFrontEnd.h) | 本地中文唤醒和可选回声消除 |
| [WifiPanel.h](WifiPanel.h) | 触屏键盘、配网和语音设置 |

串口使用 115200、8N1、换行结束。`state` 查看启动阶段和会话状态，`perf` 查看内存、连接、音频和丢包计数，`radio` 查看关联、信号和 IP 状态。`连接网络` 表示正在加入热点或等待地址，`连接中` 表示正在建立语音会话。异步连接与服务端 hello 各有 10 秒等待时限。

可选的 [USB 转发工具](extras/usb.py) 仅供调试。安装 [Python 依赖](extras/requirements.txt) 后可手动运行 `python extras/usb.py --port COM36`，通过电脑连接小智官方服务。该工具会提交设备信息，进入语音会话后还会转发语音。日常 C5 联网无需此工具。
