# Pulse 1.2 · Windows 硬件悬浮球

[![Windows x64 构建与测试](https://github.com/DoctorSteveZhou/Pulse/actions/workflows/windows.yml/badge.svg?branch=main)](https://github.com/DoctorSteveZhou/Pulse/actions/workflows/windows.yml)

Pulse 是一款适用于 Windows 10 / 11 x64 的桌面硬件监视器。用一个可拖动的悬浮球查看 CPU、内存、GPU、网速和磁盘读写，单击展开最近 32 秒的趋势。使用 C++20、Direct2D 和 DirectWrite 构建。

**[下载 Pulse 1.2 便携包（Windows x64 · ZIP）](https://github.com/DoctorSteveZhou/Pulse/releases/download/v1.2.0/Pulse-1.2-Windows-x64.zip)** · [版本说明与 SHA-256 校验值](https://github.com/DoctorSteveZhou/Pulse/releases/tag/v1.2.0)

解压后双击 `Pulse.exe` 即可运行，无需安装。升级前请从系统托盘退出旧版，新版会沿用已保存的设置。

**签名状态**　1.2 便携版尚未签名。请从本仓库的 Releases 下载，并核对发布页上的 SHA-256。[Code signing policy](./CODE_SIGNING.md) · [隐私说明](./CODE_SIGNING.md#privacy)

[从源码构建](#从源码构建) · [使用说明](./使用说明.txt) · [9 秒交互动效](./预览/Pulse-动态实测.mp4) · [MIT 许可证](./LICENSE)

启动后只显示一个小球。默认显示 CPU 占用，圆环随负载变化。单击展开，再点收起。点面板上的「−」即可隐藏，单击任务栏通知区域的 Pulse 图标或重新运行程序即可找回。

![Pulse 浅色和深色，依次展示悬浮球、标准面板和双行迷你条](./预览/Pulse-双主题.png)

蓝、紫、橙色圆环分别表示 CPU、内存、GPU 占用率。迷你条第一行保留三项占用率和可用的显卡温度，第二行的 ↓、↑、读、写依次表示下载、上传、磁盘读取、磁盘写入速率。

## 基本操作

| 想做什么 | 操作 |
| --- | --- |
| 展开或收起 | 单击小球。默认切换到其他窗口时自动收起，右键菜单可以关闭 |
| 隐藏到托盘 | 单击面板上的「−」、按鼠标中键或右键选择「隐藏到托盘」 |
| 切换球面读数 | 在收起的小球上滚动滚轮，或右键选择「球面读数」 |
| 移动和缩放 | 拖动小球，靠近边缘会吸附。Ctrl + 滚轮可调到 75% 至 150% |
| 切换迷你条和标准面板 | 右键选择展开方式，或双击面板数字、曲线区。迷你条右侧下方的双箭头也可展开标准面板 |
| 查看温度、型号和显存 | 单击标准面板上半部分，或右键选择「硬件详情」 |
| 更换网卡 | 单击下载或上传文字，或右键选择「网卡」 |
| 调整外观和置顶 | 点标准面板右上角「···」，或右键选择「外观与控制」 |
| 解除鼠标穿透 | 单击托盘图标，或再次运行程序 |

球面支持 CPU、内存、GPU 占用，显卡温度，NVMe 最高温度，下载、上传、磁盘读取和写入共 9 项。温度用摄氏度表示，圆环以 100°C 为满环。速率按 1024 进位，K、M、G 代表每秒 KB、MB、GB。各路速率分别参考近 32 秒峰值绘制，比较绝对大小请看数字。

## 设计与交互

- 默认球体直径 56 个逻辑像素，支持 42 至 84 个逻辑像素。迷你条为 330 × 72，标准面板为 330 × 306，详情与设置为 330 × 284，均不含透明阴影。小球固定在原处，面板自动选有空间的一侧，必要时缩小。
- 浅色和深色共用一套轻玻璃效果。Direct2D 使用缓存的半透明渐变、边缘高光、阴影模拟磨砂质感，不抓取桌面，也不对背景窗口做实时模糊。设置中的不透明度控制整个小组件的合成强度。
- 参考 [Apple Charts](https://developer.apple.com/design/human-interface-guidelines/charts) 和 [Motion](https://developer.apple.com/design/human-interface-guidelines/motion)。展开和收起约 175 毫秒，允许中途反向。采用 Windows 系统字体、短数字过渡、细线趋势和浅深两种外观。首次启动会读取系统的动画偏好。
- 首次使用默认为浅色、置顶，展开标准面板。升级会沿用已有的外观、位置、缩放和展开方式。关闭程序后再次启动始终先显示小球。设置保存在 `%LOCALAPPDATA%\PulseWidget\settings.ini`。不写监控日志，不添加自启动项。

[深色悬浮球](./预览/深色-悬浮球.png) · [迷你条](./预览/深色-迷你.png) · [标准面板](./预览/浅色-标准.png) · [设置](./预览/深色-设置.png)

## 结构和数据来源

- `src/main.cpp` 处理置顶、托盘、鼠标穿透、单实例、工作区定位、DPI 和锁屏通知。采样线程由事件唤醒，窗口隐藏、锁屏或显示器关闭后停止定时重绘和采样。
- `src/sensors.cpp` 使用 [PDH](https://learn.microsoft.com/windows/win32/api/pdh/nf-pdh-pdhaddenglishcounterw)、[GetSystemTimes](https://learn.microsoft.com/windows/win32/api/processthreadsapi/nf-processthreadsapi-getsystemtimes)、[GlobalMemoryStatusEx](https://learn.microsoft.com/windows/win32/api/sysinfoapi/nf-sysinfoapi-globalmemorystatusex) 与 [GetIfTable2](https://learn.microsoft.com/windows/win32/api/netioapi/nf-netioapi-getiftable2)。读取网络接口计数器，并用实际采样间隔做差分。自动模式优先物理网卡，在虚拟化环境会查询本机路由表。
- 显卡优先采用 Windows WDDM 引擎计数器与 [D3DKMT_ADAPTER_PERFDATA](https://learn.microsoft.com/windows-hardware/drivers/ddi/d3dkmthk/ns-d3dkmthk-_d3dkmt_adapter_perfdata)，部分 NVIDIA 配置可回退到 [NVML](https://docs.nvidia.com/deploy/nvml-api/)。NVMe 温度来自 [Windows 存储温度描述符](https://learn.microsoft.com/windows-hardware/drivers/ddi/ntddstor/ns-ntddstor-_storage_temperature_data_descriptor)，CPU 核心温度可选读 [Core Temp 共享内存](https://www.alcpu.com/CoreTemp/developers.html)。
- `src/renderer.cpp` 使用 Direct2D、DirectWrite 与预乘透明度的 32 位 DIB。流畅模式的曲线以 24 帧/秒为目标，节能模式为 10 帧/秒，迷你条上限为 12 帧/秒。关闭动效后随采样更新。
- `src/widget.hpp` 负责球和卡片的定位、屏幕边界、单窗口合成以及展开状态。收起时释放面板绘制缓冲区，动画停稳后关闭帧计时器。窗口隐藏时暂停采样和动画。
- `src/view.hpp` 与 `src/data.hpp` 处理显示状态、滚动数据、计数器复位、控件命中区域和单位格式。程序运行不依赖浏览器、Python 或 .NET。

## 从源码构建

[Windows x64 工作流](./.github/workflows/windows.yml) 在推送到 `main`、提交到 `main` 的拉取请求和推送 `v*` 标签时自动运行，也可在 Actions 页面手动触发。GitHub 托管的 Windows 环境会校验编译器压缩包，构建程序并运行测试。成功后可在运行记录中下载 `Pulse-Windows-x64-unsigned`，保留 14 天。该工作流不会签名或自动发布 Release。

在 Windows x64 上安装 MinGW-w64 UCRT 工具链，将包含 `g++.exe` 和 `windres.exe` 的 `bin` 目录加入 PATH。1.2 使用 GCC 16.2.0 验证。打开 PowerShell，在项目目录中执行以下命令。

~~~powershell
.\build.ps1 -Stage
.\build\Pulse.exe
~~~

程序运行时不需要编译工具链。若已有一个 Pulse 实例，重新启动会唤回原实例，测试新版本前请先从托盘退出旧版。

要运行完整测试并生成预览工具，请执行以下命令。

~~~powershell
.\build.ps1 -Stage -Tests -PreviewTools
~~~

- `-Stage` 只生成 `build\Pulse.exe`。省略此参数会复制到项目根目录的 Pulse.exe，若正在使用同一份程序请先退出。
- `-Tests` 运行核心和图形检查、隐藏窗口交互回归、实时采样测试及程序自检。
- `Pulse.exe --check` 在内存采集和绘制约 14 秒，成功返回 0。不会打开可见窗口、注册托盘图标或写偏好。
- `-PreviewTools` 编译开发用采样记录器和渲染器。执行 `build\collect.exe build\sample.dat 48` 后，可用 `build\preview.exe build\sample.dat build\view 1.7 0 34` 输出 PNG。用 `build\preview.exe build\sample.dat build\frames.bgra video 32 9` 可输出 960 × 640、48 帧/秒的 BGRA 视频帧。记录器会写入本机硬件型号和读数，不保留网卡名称。便携版不含记录器。

## 1.2 验证范围

在 Windows 11 x64 上，1,107 项核心与渲染检查和 72 项隐藏窗口交互检查均通过。独立运行 `Pulse.exe --check` 也已通过。

实机从 1.1 正常退出后更新并启动 1.2，原有设置文件内容和悬浮球位置保持不变。系统缩放 150%、应用缩放 100% 时，球体直径 84 个物理像素，含透明阴影的窗口为 129 × 129 像素。

交互测试向隔离的原生窗口发送消息，覆盖展开、收起、快速反向、拖动、右侧按钮、托盘回调、鼠标穿透和暂停采样。预览使用同一原生绘制器回放实测数据，鼠标轨迹和背景用于演示。屏幕边缘和多种 DPI 通过几何测试。1.2 尚未在混合 DPI 多屏、Windows 10 或非 NVIDIA 硬件实测。无法获取 CPU 核心温度时，主面板优先回退到频率，详情页标注不可用。

## 许可

本项目采用 [MIT 许可证](./LICENSE)。
