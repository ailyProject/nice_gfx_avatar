# NICE GFX Avatar

A 2D talking avatar library for embedded displays, with on-device lip sync, facial expressions, and full-body gestures.

NICE GFX Avatar 是用于嵌入式屏幕的二维数字人动画库。它根据单声道 PCM 音频驱动口型，将人物绘制到应用提供的 RGB565 帧缓冲。每个 `NiceGfxAvatar` 实例独立控制一个人物，可以在同一块屏幕上绘制多个实例。人物数据由应用选择，四个示例模型均位于 `examples/` 中。

[商用说明](#商用说明) · [Demo](#demo) · [安装](#安装) · [基本用法](#基本用法) · [从 Flash 或 SD 卡加载角色](#从-flash-或-sd-卡加载角色) · [从内存加载角色](#从内存加载角色) · [全身动作与语音](#全身动作与语音)

For Arduino, install the verified [NICE_GFX 1.0.0 source snapshot](https://github.com/ailyProject/nice-gfx/archive/3d75316c280cc15e08ce858553918e3113939458.zip) at commit `3d75316`.

## 商用说明

**NICE GFX Avatar 库可用于商业项目。随库提供的示例虚拟形象不可商用。** 这些形象包括小蓝肖像、黑发女性肖像、小灯和全身小蓝。商业项目请使用自行创作或已获得商用授权的虚拟形象。

You may use the NICE GFX Avatar library commercially. The sample avatars included with the library are for non-commercial use only.

## Demo

六个 Arduino 示例展示四套形象。BluePlayer 和 CustomAvatar 分别演示卡通和真人肖像，XiaoDeng 展示小灯的动态表情。FullBody、KorvoAvatar 和 BlueTalk 复用全身小蓝，分别演示动作、场景交互和联网语音对话。

### BluePlayer · 小蓝语音肖像

半身小蓝依次循环播放 `dp1.mp3`、`dp2.mp3`、`dp3.mp3`，嘴型跟随对白，表情每 5 秒切换一次。肖像背景透明，可以直接叠加到已绘制的场景上。串口发送 `A` 至 `W` 可以选择表情，`f` 从 FFat 加载 `/character.nsc`，`b` 恢复小蓝。[打开 BluePlayer 草图](examples/BluePlayer/BluePlayer.ino)

![BluePlayer 预览：透明背景上的蓝发小蓝张嘴说话](docs/images/blue-player.png)

### CustomAvatar · 自定义真人肖像

黑色短发女性的肖像以透明背景叠加到画布中央。示例静音轮播表情、五个元音口型和闭口状态，可以看到眨眼和说话时的嘴部变化。串口发送 `f` 可以从 FFat 加载自己的 `/character.nsc`，`m` 恢复示例肖像。[打开 CustomAvatar 草图](examples/CustomAvatar/CustomAvatar.ino)

![CustomAvatar 预览：透明背景上的黑发女性肖像正在演示口型](docs/images/custom-avatar.png)

### XiaoDeng · 小灯数字表情包

小灯是一颗蓝色 LED，拥有 72 个动态表情。示例从「开心」开始轮播，每段播放 3.2 秒，切换时用 0.32 秒的眨眼和转身衔接。串口发送 `01`–`72` 即可循环播放指定表情，例如 `07` 相爱、`43` 说话、`71` 点赞。发送 `a` 恢复轮播，`?` 查看中英文对照表。

发送 `v` 可播放内置对白，小灯会切到「说话」并按扬声器播放进度对口型。再次发送 `v` 切到下一段，发送 `s` 停止。离线 HTML 演示也支持试听对白和导入本地音频。

[打开 XiaoDeng 草图](examples/XiaoDeng/XiaoDeng.ino) · [离线 HTML 演示](examples/XiaoDeng/preview/index.html) · [表情图鉴与使用说明](examples/XiaoDeng/README.md)

![小灯的相爱、开心、说话和点赞动画](docs/images/xiao-deng.gif)

### FullBody · 全身动作

浅色背景上的全身小蓝自动轮播八种动作，包括单手挥手、屈膝行礼和双手比心。串口发送 `0` 至 `7` 可以选动作，`a` 恢复轮播，`e` 切换表情，`m` 恢复动作配套表情，`t` 切换摇尾。每发一次 `p` 就播放下一段语音，顺序为 `dp1.mp3`、`dp2.mp3`、`dp3.mp3`。[打开 FullBody 草图](examples/FullBody/FullBody.ino)

![FullBody 预览：全身小蓝在浅色背景前单手挥手，身后可见鲸尾](docs/images/full-body.png)

### KorvoAvatar · 触屏场景与语音

全身小蓝站在场景中央。点左侧按钮可随机切换动作或表情。右侧「音频1」「音频2」「音频3」依次对应 `dp1.mp3`、`dp2.mp3`、`dp3.mp3`，并分别切换到嵌入式实验室、公司工位和深圳 Maker Faire 场景。下图是实验室场景的实机回读画面。[打开 KorvoAvatar 草图](examples/KorvoAvatar/KorvoAvatar.ino)

![KorvoAvatar 实机画面：全身小蓝站在实验室中，两侧分别是动作、表情和语音按钮](docs/images/korvo-avatar.png)

### BlueTalk · 全身小蓝语音对话

小蓝在深圳 Maker Faire 展位前与人对话。轻触屏幕或说「小蓝小蓝」即可唤醒，口型跟随回复声音，表情和动作随对话变化。触屏可配网、调音量和修改唤醒词。示例面向 ESP32-P4X + C5、ST7102 和 ES8311，需要小智 Arduino 库及随附的 C5 编译脚本。[打开 BlueTalk 草图](examples/BlueTalk/BlueTalk.ino) · [编译、分区和使用说明](examples/BlueTalk/README.md)

![BlueTalk 展会场景：全身小蓝站在深圳 Maker Faire 展台前](examples/BlueTalk/preview.png)

## 安装

在 Arduino IDE 中选择「项目 → 加载库 → 添加 .ZIP 库」，或把整个 `nice_gfx_avatar` 文件夹放入草图簿的 `libraries` 目录。项目通过 `#include <NiceGfxAvatar.h>` 引用核心库。运行随附的屏幕示例时还需安装 `NICE_GFX`。

## 基本用法

使用头文件模型时，只需把所选形象的整个 `src/model` 目录复制到自己的草图中，引入模型头文件，并在 `setup()` 中调用无参的 `avatar.begin()`。构造函数的第二个可选参数指定 RGB565 底色，例如 `NiceGfxAvatar avatar(BluePortrait, 0xFFFF);`。也可以创建空实例，在运行时从文件系统加载分层肖像。[文件加载示例](#从-flash-或-sd-卡加载角色)

| 示例形象（不可商用） | 复制的模型目录 | 对象声明 |
| --- | --- | --- |
| 小蓝肖像 | [BluePlayer/src/model](examples/BluePlayer/src/model) | `NiceGfxAvatar avatar(BluePortrait);` |
| 黑发女性肖像 | [CustomAvatar/src/model](examples/CustomAvatar/src/model) | `NiceGfxAvatar avatar(BlackBobPortrait);` |
| 小灯 | [XiaoDeng/src/model](examples/XiaoDeng/src/model) | `NiceGfxAvatar avatar(XiaoDeng);` |
| 全身小蓝 | [FullBody/src/model](examples/FullBody/src/model) | `NiceGfxAvatar avatar(BlueFullBody);` |

下面以小蓝肖像为例。在 `setup()` 中调用一次 `startAvatar()`，播放音频时将采样送入 `onPlaybackBlock()`，显示循环中逐帧调用 `drawFrame()`，再把帧缓冲提交到屏幕。

```cpp
#include <NiceGfxAvatar.h>
#include "src/model/BluePortrait.h"
using namespace nice_gfx_avatar;

NiceGfxAvatar avatar(BluePortrait);
Voice voice;   // 每路语音一个实例
Speech speech;

bool startAvatar() {
    if (!avatar.begin()) return false;
    return avatar.setExpression("happy");
}

// 每次传送 256 个连续采样，16 kHz、单声道、有符号 16 位 PCM。
void onPlaybackBlock(const int16_t* pcm256) {
    speech = voice.push(pcm256);
}

// screen 包含 RGB565 指针、可见宽高和行跨度。行跨度的单位是像素。
bool drawFrame(float dtSeconds, Surface screen) {
    avatar.update(dtSeconds, speech);
    return avatar.draw(screen);
}
```

两个肖像模型的原始尺寸都是 256×256。调用方分配帧缓冲。只做静音动画时，每帧调用 `avatar.update(dtSeconds)` 即可，时间单位为秒。如果音频和画面都要排队，请保留每个音频块对应的 `Speech`。拿到下一帧的缓冲后，选用画面预计上屏时正在播放的那一块。BluePlayer 和 FullBody 展示了如何用音频 DMA 与屏幕刷新时间戳对齐口型。

### 绘制尺寸、位置和多个数字人

| 调用 | 绘制效果 |
| --- | --- |
| `avatar.draw(screen)` | 将整个画布交给模型。示例肖像从左上角按原尺寸绘制，小灯等比缩放并居中，全身小蓝使用整块画布取景。 |
| `avatar.draw(screen, x, y)` | 在指定左上角按模型原始尺寸绘制。 |
| `avatar.draw(screen, x, y, w, h)` | 保持宽高比，将模型居中放入指定矩形。矩形内多出的边距保留原有像素。 |

坐标、宽高均以 `screen` 的像素为单位。超出屏幕的部分自动裁剪，负坐标可用于人物入场动画。`avatar.width()`、`avatar.height()` 返回模型原始尺寸。使用透明肖像时，每帧先重绘背景，再调用 `draw()`，以清除上一帧人物移动留下的像素。

每帧先绘制场景背景，再按从后到前的顺序绘制各个对象。下面左侧的人物使用头文件，右侧的人物来自已挂载的 SD 卡，两路口型可以独立更新。

```cpp
#include <NiceGfxAvatar.h>
#include <SD.h>
#include "src/model/BluePortrait.h"
using namespace nice_gfx_avatar;

NiceGfxAvatar left(BluePortrait);
NiceGfxAvatar right;

bool startPair() {
    return left.begin() && right.begin() && right.load(SD, "/guest.nsc");
}

bool drawPair(Surface screen, float dtSeconds, const Speech& leftSpeech, const Speech& rightSpeech) {
    left.update(dtSeconds, leftSpeech);
    right.update(dtSeconds, rightSpeech);
    const int mid = screen.width / 2;
    return left.draw(screen, 0, 0, mid, screen.height) &&
           right.draw(screen, mid, 0, screen.width - mid, screen.height);
}
```

### 表情与口型

`voice.push(pcm256)` 每次分析 16 毫秒音频，返回的 `Speech` 包含口型（闭口、A、I、U、E、O）、张口幅度、圆唇程度和音量。每路连续音频使用一个 `Voice` 实例。切换音源或跳播时，先调用 `voice.reset()` 清除上一段语音的状态。

调用 `avatar.setExpression("happy")` 可以切换表情。每帧用 `avatar.update(dtSeconds, speech)` 同步口型，音频停止后继续传入 `Speech{}`。短停顿时人物会合唇，安静 2 秒后嘴部逐渐恢复当前表情。最近一次发声或表情指令过去 10 秒后，人物回到平静。真人肖像还可以用 `avatar.update(dtSeconds, speech, 0.f)` 让头部微动逐渐停稳，同时保留口型和表情。

小灯支持下列 23 个通用表情键。要从全部 72 个动画中选择，先在 `begin()` 成功后调用 `auto* player = xiao_deng::player(avatar);`。例如 `player->play("thumbs_up")`、`player->play("点赞")` 和 `player->play(71)` 都会播放「点赞」。[小灯的表情选择与语音口型](examples/XiaoDeng/README.md#在自己的草图中使用)

`setExpression()` 接受以下表情键。

```text
neutral happy curious worried laughing funny sad angry crying loving
embarrassed surprised shocked thinking winking cool relaxed delicious
kissy confident sleepy silly confused
```

## 从 Flash 或 SD 卡加载角色

把 NSC1 分层肖像包放入 Flash 文件系统或 SD 卡，先由应用挂载文件系统，再将文件系统对象和文件路径传给 `avatar.load()`。下面以 LittleFS 为例。

```cpp
#include <NiceGfxAvatar.h>
#include <LittleFS.h>
using namespace nice_gfx_avatar;

NiceGfxAvatar avatar;

bool startFromLittleFS() {
    return avatar.begin() && avatar.load(LittleFS, "/character.nsc");
}
```

| 素材位置 | 头文件 | 加载调用 |
| --- | --- | --- |
| Flash（LittleFS） | `<LittleFS.h>` | `avatar.load(LittleFS, "/character.nsc")` |
| Flash（FFat） | `<FFat.h>` | `avatar.load(FFat, "/character.nsc")` |
| Flash（SPIFFS） | `<SPIFFS.h>` | `avatar.load(SPIFFS, "/character.nsc")` |
| SD 卡（SD） | `<SD.h>` | `avatar.load(SD, "/character.nsc")` |
| SD 卡（SD_MMC） | `<SD_MMC.h>` | `avatar.load(SD_MMC, "/character.nsc")` |

路径相对于所选文件系统的根目录，例如卡上的 `avatars/guest.nsc` 对应 `"/avatars/guest.nsc"`。加载成功后，对象持有角色数据，绘制时无需继续读文件。再次调用 `load()` 可以换人，失败时返回 `false` 并保留当前角色。通过构造函数指定了头文件模型的对象，可以调用 `begin()` 恢复该模型。

## 从内存加载角色

如果已有包含 NSC1 字节数组的头文件，可以直接从内存加载。数组必须在角色使用期间保持有效。下面假设 `MyCharacter.h` 中的数组名为 `niceAvatarCharacter`。

```cpp
#include <NiceGfxAvatar.h>
#include "MyCharacter.h"
using namespace nice_gfx_avatar;

NiceGfxAvatar avatar;

bool startFromMemory() {
    return avatar.begin() && avatar.load(niceAvatarCharacter, sizeof niceAvatarCharacter);
}
```

## 全身动作与语音

全身小蓝的八种动作依次是站立、移重心、单手挥手、摊手、屈膝行礼、双手叉腰、双手挥手和双手比心。每个动作都能搭配 23 种表情。切换动作时，身体和手臂从当前姿态和速度继续过渡，双耳、呆毛、发梢和尾巴随身体运动。可以通过 `fullbody::performer(avatar)` 选择动作并控制摇尾。

```cpp
#include <NiceGfxAvatar.h>
#include "src/model/BlueFullBody.h"
using namespace nice_gfx_avatar;
NiceGfxAvatar avatar(BlueFullBody);

bool greet() {
    if (!avatar.begin()) return false;
    auto* body = fullbody::performer(avatar);
    body->setAction(fullbody::Action::Wave);
    avatar.setExpression("happy");
    body->setTailWag(true);
    return true;
}

void renderFrame(uint16_t* pixels, int w, int h, int stride, float dtSeconds) {
    avatar.update(dtSeconds);
    // 先绘制本帧背景，再合成角色。stride 以 RGB565 像素为单位。
    avatar.draw({pixels,w,h,stride});
}
```
