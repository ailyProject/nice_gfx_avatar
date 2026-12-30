# XiaoDeng · 小灯数字表情包

小灯是一颗蓝色 LED，拥有 **72 个动态表情**。打开 [Arduino 示例](XiaoDeng.ino) 后，小灯会从 `14 开心` 开始按编号轮播。每段动画保留 80 帧，每帧 40 毫秒。切换时，小灯会眨眼并平滑移动到下一个姿势。示例静音运行，无需 SD 卡、网络或音频硬件。

![小灯的相爱、开心、说话、点赞四段动画](../../docs/images/xiao-deng.gif)

## 离线预览

在浏览器里直接打开 [preview/index.html](preview/index.html)。页面内置和草图相同的 C++ 绘制代码，支持按中文名、英文名或编号搜索。点英文代码可以复制整行调用，点编号按钮可以复制串口指令。用左右方向键切换表情，空格暂停或继续。拖动进度条可查看原动画的任意一帧。

打开「自动轮播」后会按当前搜索结果依次播放。可以用「平滑过渡」开关比较两种切换效果。

## 打开示例

草图沿用本库的 JC4880P443CIW 屏幕预设，使用 ST7701、800×480 横屏和 GPIO 23 背光。安装 [本库与 NICE_GFX 1.0.0](../../README.md#安装) 后，打开 Arduino IDE 的「文件 → 示例 → NICE GFX Avatar → XiaoDeng」。

本次编译使用 Arduino-ESP32 4.0.0、ESP-IDF 6.1.1 和 ESP32-P4 v3.0 及以上目标，启用 PSRAM，选择 16 MB Flash 和 3 MB 应用分区。程序占用 2,460,144 字节。使用同级目录中的 `nice_gfx` 时，可以在本库根目录运行以下命令。

```sh
arduino-cli compile --fqbn esp32:esp32:esp32p4:ChipVariant=postv3,PSRAM=enabled,FlashSize=16M,FlashMode=dio,PartitionScheme=app3M_fat9M_16MB,CDCOnBoot=default --library ../nice_gfx --library . examples/XiaoDeng
```

## 串口控制

将串口监视器设为 **115200**。发送两位编号后立即生效，可以带换行。前九个表情也可以发送一位数字加换行。

| 发送 | 效果 |
| --- | --- |
| `01`–`72` | 循环播放指定表情。例如 `07` 相爱、`43` 说话、`71` 点赞 |
| `n` / `p` | 切到下一个 / 上一个表情并循环播放，首尾相接 |
| `a` | 当前动画播完后继续自动轮播 |
| `?` | 打印全部编号、中文名和英文名 |

## 在自己的草图中使用

复制整个 [src/model](src/model) 目录到自己的草图中。模型原始尺寸为 320×320，默认背景透明。每帧先重绘背景，再调用 `draw()`，小灯会在目标区域内等比缩放并居中。

```cpp
#include <NiceGfxAvatar.h>
#include "src/model/XiaoDeng.h"
using namespace nice_gfx_avatar;

NiceGfxAvatar avatar(XiaoDeng);
xiao_deng::Player* player = nullptr;

bool startXiaoDeng() {
    if (!avatar.begin()) return false;
    player = xiao_deng::player(avatar);
    return player && player->play("happy");
}

bool drawXiaoDeng(Surface screen, float dtSeconds, const Speech& speech = {}) {
    avatar.update(dtSeconds, speech);
    return avatar.draw(screen);
}
```

启动成功后，选择「点赞」时可任选一种写法。

```cpp
player->play("thumbs_up");  // 英文名
player->play("点赞");       // 中文名
player->play(71);           // 编号
```

- 切换时调用一次 `play()`，随后正常调用 `update()` 和 `draw()`。重复选择同一表情会从头播放。英文名使用小写字母和下划线，中文名使用 UTF-8。无效输入会返回 `false` 并保留当前动画。
- 编号从 1 开始。`xiao_deng::key(71)` 返回 `"thumbs_up"`，`xiao_deng::name(71)` 返回 `"点赞"`。`player->number()` 返回选中的编号，`player->frame()` 返回 0–79。重新加载模型后需重新取得播放器指针。
- `play()` 也支持本库的 [23 个通用英文键](../../README.md#表情与口型)，选中的动画会持续循环。若需要空闲 10 秒后回到 `17 目移`，可改用 `avatar.setExpression("happy")`。
- 选择 `player->play("talking")` 后，静音时播放「说话」原动画。传入 `Voice::push()` 得到的 `Speech` 后，嘴型跟随开口幅度和圆唇程度。短暂停顿时嘴巴合上，静音 2 秒后恢复原动画。通用 `neutral` 状态接到语音时会自动显示「说话」，其他表情保留原动作。

### 平滑过渡

切换表情时，播放器根据当前灯体的位置和角度插入 **8 帧（0.32 秒）** 过渡。快速连续切换会从屏幕上的当前姿势继续。过渡结束后完整播放目标动画的 3.2 秒，单个表情自身循环时不插入过渡。首次显示会直接绘制第一帧。

可以用 `player->setTransitions(false)` 关闭过渡，传入 `true` 重新开启。使用示例草图时修改顶部的 `SmoothTransitions` 即可。过渡过程中 `frame()` 保持为 0，`transitionFramesLeft()` 返回剩余过渡帧数。

## 表情图鉴

![小灯表情 01–72](../../docs/images/xiao-deng.png)

### 中英文调用对照

| 编号 | 中文名 | 英文名 | 编号 | 中文名 | 英文名 |
| --- | --- | --- | --- | --- | --- |
| 01 | 愤怒 | `angry` | 02 | 查看 | `inspect` |
| 03 | 悲伤 | `sad` | 04 | 极速 | `speed` |
| 05 | 调皮 | `playful` | 06 | 寒冷 | `cold` |
| 07 | 相爱 | `in_love` | 08 | 晕厥 | `dizzy` |
| 09 | 好 | `ok` | 10 | 困 | `sleepy` |
| 11 | 无语 | `speechless` | 12 | 查找 | `find` |
| 13 | 吹泡 | `blow_bubble` | 14 | 开心 | `happy` |
| 15 | 热 | `hot` | 16 | 欢快 | `cheerful` |
| 17 | 目移 | `glance` | 18 | 发光 | `glow` |
| 19 | 稍等 | `wait` | 20 | 亲亲 | `kiss` |
| 21 | 激动 | `excited` | 22 | 扫描 | `scan` |
| 23 | 喜欢 | `like` | 24 | 力竭 | `exhausted` |
| 25 | 闭麦 | `mute` | 26 | 点头 | `nod` |
| 27 | 掉线 | `disconnected` | 28 | 出错 | `error` |
| 29 | 没听清 | `didnt_hear` | 30 | 庆祝 | `celebrate` |
| 31 | 偷瞄 | `peek` | 32 | 得意 | `cool` |
| 33 | 提醒 | `reminder` | 34 | 委屈 | `hurt` |
| 35 | 吓一跳 | `startled` | 36 | 搜索 | `search` |
| 37 | 摇头 | `shake_head` | 38 | 害羞 | `shy` |
| 39 | 侧目 | `side_eye` | 40 | 休眠 | `sleep` |
| 41 | 喷嚏 | `sneeze` | 42 | 灵感 | `idea` |
| 43 | 说话 | `talking` | 44 | 惊讶 | `surprised` |
| 45 | 尴尬 | `embarrassed` | 46 | 思考 | `thinking` |
| 47 | 疑惑 | `confused` | 48 | 唤醒 | `wake_up` |
| 49 | 眨眼 | `wink` | 50 | 许愿 | `make_a_wish` |
| 51 | 得意洋洋 | `smug` | 52 | 窒息 | `breathless` |
| 53 | 满头问号 | `question_marks` | 54 | 要命 | `overwhelmed` |
| 55 | 看不透 | `look_closer` | 56 | 拜拜 | `goodbye` |
| 57 | 不看 | `cover_eyes` | 58 | 迷茫 | `lost` |
| 59 | 笑晕 | `laughing_hard` | 60 | 又不是不能用 | `good_enough` |
| 61 | 哦！ | `oh` | 62 | 好耶 | `yay` |
| 63 | 愣住 | `stunned` | 64 | 妙啊 | `brilliant` |
| 65 | 无奈 | `shrug` | 66 | 惊喜 | `delighted` |
| 67 | 没招了 | `out_of_ideas` | 68 | 什么？ | `what` |
| 69 | 委屈巴巴 | `crying` | 70 | 惊呆 | `shocked` |
| 71 | 点赞 | `thumbs_up` | 72 | 谢谢 | `thanks` |

## 素材与验证

[paths.h](src/model/paths.h) 已包含全部表情。[渲染器](src/model/raster.h) 在 RGB565 帧缓冲上直接绘制矢量轮廓，过渡复用同一套灯体和闭眼轮廓，只需轮廓边表和一行覆盖率缓存。轮廓简化和 RGB565 量化会让细线与原 GIF 略有差异。

只有更新素材或渲染代码时才需要重建数据。编号、中英文名和预览帧由 [expressions.json](extras/expressions.json) 定义。转换器会在输入目录及子目录查找 `NN-名称.gif`，每个中文名对应一个 320×320、80 帧、帧间隔 40 毫秒的文件。

在库根目录使用 Node.js 22 和 `sharp` 运行 [素材转换器](extras/pack.cjs)。[预览生成脚本](extras/preview.cjs) 使用 Zig 0.15.2 将同一渲染器编译为 WebAssembly，更新现有 HTML 文件内的模型和名称。

```sh
node examples/XiaoDeng/extras/pack.cjs "<assistant-faces 目录>"
node examples/XiaoDeng/extras/preview.cjs
```

[主机测试](extras/check.cpp) 检查全部 5,760 帧、中英文选择、循环、相邻表情过渡、中途切换、通用表情、独立实例、语音口型和裁剪。可在支持文件通配符的终端中运行。

```sh
c++ -std=c++17 -O2 -Isrc examples/XiaoDeng/extras/check.cpp src/*.cpp -o check-xiaodeng
./check-xiaodeng
```
