# SwiftThrust

[![采集端 STM32F411](https://img.shields.io/badge/STM32F411-ADS1220-17587a)](Acquisition/README.md)
[![手持端 STM32G071](https://img.shields.io/badge/STM32G071-LoRa-435c88)](Controller/README.md)
[![CSV 时间与力](https://img.shields.io/badge/CSV-s%20%2F%20N-237962)](PROTOCOLS.md)

**SwiftThrust 是一套用于四线应变桥传感器的无线测力采集系统。** 在手持端选择标定方式、空载置零并开始记录。采集板将时间和力直接写入 microSD（TF）卡，取卡即可在 Excel 或 Underline 中查看力随时间变化的曲线。

[下载中文操作手册（Word）](docs/SwiftThrust-采集卡操作手册.docx) · [点火输出](docs/点火输出.md) · [文档目录](docs/README.md)

[![Underline RETLDC 中的推力曲线。横轴为时间，单位秒，纵轴为推力，单位牛顿。](docs/images/underline-force-curve.png)](docs/images/underline-force-curve.png)

*Underline RETLDC 0.1.0 曲线视图，点击图片可查看原图。* [查看 Underline 项目](https://github.com/aleistercrowleybeast666/Underline_RETLDC)

## 实物与外壳

左侧蓝色设备是手持端，右侧灰色设备是采集端。V15 外壳模型包含两端的 STL 打印件、STEP 模型和 FreeCAD 源文件。

<p align="center">
  <a href="docs/images/swiftthrust-hardware.jpg"><img src="docs/images/swiftthrust-hardware.jpg" width="400" alt="蓝色手持端与灰色采集端的实物照片"></a>
</p>

[硬件发布](https://github.com/aleistercrowleybeast666/SwiftThrust/releases/tag/hardware)：[外壳模型](https://github.com/aleistercrowleybeast666/SwiftThrust/releases/download/hardware/SwiftTrust_Final_V15.zip) · [装配视频（1 分 21 秒）](https://github.com/aleistercrowleybeast666/SwiftThrust/releases/download/hardware/SwiftTrust_V15_Assembly.mp4) · [采集端 PCB](https://github.com/aleistercrowleybeast666/SwiftThrust/releases/download/hardware/SwiftThrust-Acquisition-2026-12-02.epro2) · [手持端 PCB](https://github.com/aleistercrowleybeast666/SwiftThrust/releases/download/hardware/SwiftThrust-Controller-2026-12-02.epro2) · [PCB 说明](hardware/pcb/README.md)

## 测量与数据

| 环节 | SwiftThrust 的处理方式 |
| --- | --- |
| 采样 | STM32F411 读取 ADS1220 的单路差分输入。当前时钟配置下，理论连续采样率约为 1,977 样本/秒。 |
| 标定 | 可用空载与已知载荷做两点标定，也可输入铭牌量程与额定输出（mV/V）。方法与参数保存在当前 TF 卡上。 |
| 置零与操作 | STM32G071 手持端通过 LoRa 与采集板通信。旋钮和 OLED 支持手动置零、采集前自动置零，以及中英文切换。 |
| 记录 | 每次采集新建一个 CSV 文件。两列分别是相对时间 `Time (s)` 和有符号力值 `Force (N)`，无效样本留下的时间间隔会保留。 |

[传感器配置与标定](Models/CALIBRATION.md) · [CSV 格式与示例](PROTOCOLS.md) · [R8 无线协议](Models/LORA_PROTOCOL_R8.md)

## 工作区目录

采集端和遥控端分别在 VS Code 窗口中打开各自的工作区。在 EIDE 状态栏选择正式目标 **ReferenceApp**，按 `F7` 编译。

- [采集端 STM32F411 工作区](Acquisition/SwiftThrust_Acquisition.code-workspace)
- [遥控端 STM32G071 工作区](Controller/SwiftThrust_Controller.code-workspace)

两个工作区的源代码管理面板都使用仓库根目录的 Git。共用配置和源码放在根目录 `Common`，跨板源码由各自的 EIDE 工程通过相对路径引用。两端的 `.eide/eide.yml` 和工作区文件随仓库提交，机器专用的 `.eide/env.ini` 和各板的 `build/eide/` 由 Git 忽略。各板源码按职责分层。

| 目录 | 内容 |
|---|---|
| `Core`、`APP` | 板级入口、HAL 配置和应用流程 |
| `BSP`、`Devices` | HAL 外设适配和器件驱动 |
| `Modules` | 采集、标定、无线会话与状态管理 |
| `Acquisition/FATFS` | 写卡、文件回读和 SDIO 适配 |
| `Acquisition/Middlewares` | 两端使用的第三方源码 |
| `Common`、`Models` | 共享配置和任务类型、主机验证与协议资料 |
| 各板的 `tests` | 离线 LinkCheck 入口与链接脚本 |

### 离线构建与检查

`python -X utf8 -B Models/run_host_tests.py`，英文加 `--english`，可通过 `HOST_CC` 指定主机编译器。另可运行 `check_link_runtime.py`、`check_reference.py`、`check_ignition_f4.py`、`validate_candidates.py`。离线 EIDE 构建脚本用 PyYAML 读取工程配置。安装 `PyYAML` 并配置 `SDK_ROOT`、`ARM_GCC_ROOT` 后，`python -X utf8 -B Models/build_reference.py --artifacts` 将稀疏 HEX 和 ELF 生成到 `dist/`。

## 硬件与版本记录

维护者已于 2026 年 12 月确认完成整机检查与调试。各版硬件改动和测试范围可在对应记录中查阅。

- [双板参考应用、GPIO 与构建配置](Models/REFERENCE_APPLICATION.md)
- [遥控端编码器引脚迁移](Models/CONTROLLER_ENCODER_REMAP_20261108.md) · [采集端 PCB 复核](Models/MERGE_REVIEW_20261107.md)
- [采集端引脚迁移](Models/ACQUISITION_PIN_REMAP_20261101.md) · [早期硬件适配记录](Models/R8_HARDWARE_ADAPTATION_20261029.md)
- [R8 交付与测试记录](Models/R8_DELIVERY.md) · [旧版 R7 协议](Models/LORA_PROTOCOL.md)

R8 与 R7 的无线协议不兼容，两端需使用相同协议版本。历史 STLOG001 日志仍可用仓库内的导出器读取。
