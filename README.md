# zxic-gif-player
A simple gif player for ZX297520 mifi devices with screen.
一个为 ZX297520 芯片带屏随身 WiFi 设计的简单 GIF 播放器。

## Usage
After compiling, upload the binary to `/bin` or any directory where executables can be placed, then run `chmod +x` to give executable permission. Use `gif-player <gif path>` to start playing.
使用方法：编译后上传到 `/bin` 或任何可执行程序目录，然后执行 `chmod +x` 赋予可执行权限，使用 `gif-player <gif 路径>` 开始播放。

## Note
Note: Since programs like `zte_mmi` and `zte_mifi` will overwrite the screen content, you need to kill them before using the player.
注意事项：由于 `zte_mmi` 和 `zte_mifi` 等程序会覆写屏幕内容，使用播放器前需要先终止这些进程。

以下是AI生成的README
# Embedded GIF Player for Linux Framebuffer (`gif-player`)

这是一个专为嵌入式 ARM 设备（如中兴/ZTE 随身 WiFi MMI 模块）定制的**超轻量、高性能 GIF 播放器**。程序直接操作 Linux 帧缓冲设备 `/dev/fb0` 进行高帧率画面渲染。

本项目通过多层级的底层算法优化，在仅有 32MB 内存、低主频且无硬件除法器的嵌入式 CPU 上，成功将 $500 \times 500$ 大尺寸 GIF 的单帧解码及渲染开销降低了 **5 倍**（从 250ms 缩短至 50ms 左右），完美解决了卡顿与错帧问题。

---

## 核心特性与极致优化

1. **LCD 屏幕唤醒与亮度管理**  
   - 自动检测并唤醒 LCD 背光（调用专用 `ioctl` 唤醒指令 `0x40044C02`）。
   - 初始化屏幕亮度至最高级别（调用亮度指令 `0x40044C03`）。

2. **直通式屏幕渲染模式 (Direct Scale & Render)**  
   - 摒弃了传统的 $RGB \to Canvas \to Scale \to Framebuffer$ 的四阶段管线。
   - 直接读取 LZW 解压后的 8位索引数据，并在 Nearest Neighbor（最近邻）缩放遍历过程中，就地将其转换为 16位大端 RGB565 数据直接写入显存，**使图层合并渲染（`rend`）时间归零 (0ms)**，并为系统节省 750KB 以上的内存。

3. **零系统调用解压 (User-Space Memory Buffering)**  
   - 启动时一次性将 GIF 文件读入用户态缓存，重写了 `read` 与 `lseek` 逻辑。
   - 完全消除了 LZW 码流解析时数十万次微小 `read` 系统调用所导致的内核上下文切换（Context Switch）开销。

4. **无分支/无除法解压快速通道 (Fast Path Decoder)**  
   - 针对绝大多数全屏、非交错的 GIF 帧，解压回溯循环被精简为**纯粹的连续内存地址自减赋值**，去除了繁琐的坐标跟踪与边界判断。

5. **帧率自适应与精准 Delta 纠偏**  
   - 精准读取 GIF 文件各帧设定的延迟，并在每次休眠前扣除实际的 CPU 解码与写入时间，防止多帧累积造成播放过慢。

6. **干净的屏幕恢复与退出**  
   - 注册 `SIGINT` (Ctrl+C) 与 `SIGTERM` 信号捕获。
   - 启动时备份原始显存，在播放器退出时自动还原原始屏幕（如 ZTE MMI 默认菜单），防止画面残留。

---

## 文件结构

* `gif-player.c` - 主控制逻辑、信号处理、ZTE MMI LCD 唤醒、显存映射与直通渲染缩放。
* `gifdec.c` - LZW 核心解码器、用户态缓冲读写及快速通道回溯算法。
* `gifdec.h` - GIF 解码器的结构体及函数接口定义。
* `Makefile` - 用于编译和静态链接的规则，加入了 `-Os` 和 `--gc-sections` 优化以减小体积。

---

## 编译与安装

### 1. 交叉编译 (以 Buildroot uClibc 工具链为例)

在开发主机上执行：
```bash
# 清理旧文件
make clean

# 编译为可执行文件
make
```
*编译完成后会在当前目录下生成经过 `strip` 剪裁的二进制文件 `gif-player`*

### 2. 部署到设备
利用 `adb` 将编译生成的播放器推送到嵌入式设备的/bin目录：
```bash
adb push gif-player /bin/gif-player
```

---

## 运行与操作

在设备终端中执行：
```bash
# 播放指定的 GIF 动图
/bin/gif-player /tmp/test.gif
```

* **循环播放**：播放器默认会对 GIF 进行无限循环播放。如果文件存在尾部损坏或不完整，播放器会自动容错并重头开始播放。
* **优雅退出**：在终端按下 **`Ctrl + C`**，播放器会瞬间捕获信号，清理已映射的内存、恢复设备屏幕在播放前的状态并干净地退出。
