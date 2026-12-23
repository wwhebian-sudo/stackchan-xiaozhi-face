# StackChan 小智语音脸（CoreP4X 版）

把小智（xiaozhi-esp32）跑在 M5Stack CoreP4X 上、插在 StackChan 底座里用时，屏幕这张脸不该是 21 张静态贴图轮播，底座那两个舵机也不该只是摆设。

这个仓库是 [xiaozhi-esp32](https://github.com/78/xiaozhi-esp32) **v2.6.0 的一个 fork**，只做两件事：

1. **重写脸部渲染** —— 全部用 LVGL 原生对象程序化绘制，不用任何位图素材；表情、眨眼、微表情、被戳一下的反应、发呆 120 秒后睡着，都是连续插值出来的。
2. **接管底座舵机** —— 直接驱动 StackChan 底座的 Feetech SCS0009（SCSCL 协议），让小智能真的转头、抬头。

![脸部预览](docs/face-preview.png)

## 相比上游改了什么

| 文件 | 改动 |
|---|---|
| `main/boards/m5stack/corep4x/stackchan_face.{h,cc}` | 新增：程序化脸部渲染器 |
| `main/boards/m5stack/corep4x/stackchan_servo.{h,cc}` | 新增：SCS0009 总线驱动 + 一套自检工具 |
| `main/boards/m5stack/corep4x/m5stack_corep4x.cc` | 接入脸部与舵机，处理表情事件、唤醒、屏幕方向 |
| `main/display/lcd_display.cc` | 表情切换改由新的脸部渲染器承接 |
| `main/assets/lang_config.h` | 少量文案 |

其余保持上游 v2.6.0 原样，方便日后跟进上游更新。上游的 README 原文放在 `docs/UPSTREAM-README*.md`。

## 脸部是怎么画的

- **眼睛**：胶囊形眼白 + 瞳孔 + 高光，另外两套官方 StackChan 眼型（`^ ^` 开心弧、`> <` 挤眼）做交叉淡入，不是硬切；瞳孔会随思考左右漂移，说话时凝视会散一点。
- **嘴**：真正的上下两片唇，张嘴露出中间深色底与粉色舌头，而不是换成椭圆。
- **眉毛**：三段折线，可倾斜、可抬、可淡出 —— 生气内端下压，难过内端上抬。
- **少女系细节**：上睫毛弧、双眼皮细线、外眼角三根飞扬睫毛、鼻头小点、双层腮红 + 两道斜向高光。
- **动效分层**：眼睛插值快、嘴唇慢；眨眼左右不同步，偶尔连眨两下；静止时每 6 秒左右来一次微表情（挑眉、撇嘴、鼓腮）。
- **互动**：点一下屏幕 → 先惊讶再开心，叠在当前表情上，不用事后恢复；120 秒没人理 → 打瞌睡进入睡眠态。
- **性能**：小智的 LVGL 端口只给一块 480×50 的内部 SRAM 绘制缓冲，任何一次全屏失效都会变成条带刷屏。所以脸部根容器永不移动，每处样式/尺寸/坐标写入前先跟缓存比对；动画时约 30fps，静止时自动降频。

## 舵机是怎么接的

底座**不**把舵机指令转发给 PY32 IO 扩展芯片 —— 舵机总线是直接从 M5-Bus 的 21/22 脚引出来的，在 CoreP4X 上落在 **GPIO39（TX）/ GPIO12（RX）**。PY32 只负责舵机供电和 RGB 灯。

- 两颗 Feetech **SCS0009**，SCSCL 协议，1 Mbps 半双工 TTL，挂在同一根线上。
- ID 1 = 水平（可 360° 连续转），ID 2 = 俯仰（约 90° 行程）。
- 机械零点原始值：水平 460、俯仰 620（`kYawZero` / `kPitchZero`）。
- 发完一帧必须立刻把引脚交还高阻，否则舵机的回包会被自己压掉 —— 这是半双工总线最容易踩的坑。

`stackchan_servo` 里留了一套排查工具，接手别人的底座时很好用：`Ping()`（唯一可信的“舵机活着吗”）、`ScanIds()`（扫 1~12 号 ID）、`ScanRx()`（逐个候选 RX 脚试回包）、`RawDump()`（原样收 50ms 十六进制）、`BitBangFrame()`（绕过 UART 直接 GPIO 打波形）、`SetBaud()`（1 Mbps 之外的线速）。

## 编译

ESP-IDF 5.x，目标 `esp32p4`：

```bash
idf.py set-target esp32p4
idf.py menuconfig      # Xiaozhi Assistant → Board Type → M5Stack CoreP4X
idf.py build
idf.py -p COM5 flash monitor
```

依赖走 IDF Component Manager（`main/idf_component.yml`），首次 `idf.py build` 会自动拉取；**仓库里不带 `managed_components/` 和 `build/`**，这是刻意的。上游也提供了打包脚本：

```bash
python3 scripts/build.py m5stack/corep4x --name m5stack-corep4x --zip
```

## firmware 里的 bin

`firmware/stackchan-xiaozhi-corep4x-v1.1.5.bin` 是 13.1MB 的**合并镜像**（bootloader + 分区表 + app + 资源），对应 16MB Flash：

```bash
esptool --chip esp32p4 -p COM5 write_flash 0x0 firmware/stackchan-xiaozhi-corep4x-v1.1.5.bin
```

刷完第一次开机需要配网，流程和上游一致。

## 已知限制

- 只在 480×480 的 CoreP4X 上验证过；换分辨率要重算 `scale_` 之外的若干常量。
- 舵机驱动假设底座是官方 StackChan 底座（SCS0009、M5-Bus 直连）；第三方底座若把舵机挂在 PY32 后面，需要改总线引脚。
- IMU 抖动接口 `NotifyMotion()` 留了钩子，但没有在板级代码里接上。
- 脸部依赖小智的情绪事件（neutral / happy / angry / sad …），上游若改动情绪枚举，需要同步映射表。

## 许可与致谢

- **MIT**，见 `LICENSE`；上游版权归 深圳新智未来科技有限公司 及 Project Contributors，本 fork 的脸部与舵机部分版权归 hebian。
- 上游项目：[78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32)
- [LVGL](https://github.com/lvgl/lvgl)（MIT）：脸部全部由 LVGL 对象绘制。
- [M5Unified](https://github.com/m5stack/M5Unified) 生态与 M5Stack CoreP4X 板级资料：硬件引脚依据 M5Stack 官方原理图。
