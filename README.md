# SwiftThrust R8

高速原始推力采集、TF日志与无线遥控系统。仓库名为SwiftTrust，本地项目名SwiftThrust。采集端STM32F411RCT6 + ADS1220 + SDIO/FatFs；遥控端STM32G071KBT6 + SSD1306 + 编码器；无线E28-2G4M12SX。

R8 支持基础任务状态、Pair/UID/会话/32 位事务和七类无线消息。0.96 寸 OLED 的主菜单与任务页采用双列，顶栏显示两端电池电压和链路状态。默认中文，“状态与设置”的语言项可即时切换中文和英文，重启后恢复编译默认值。进入子菜单和 START 确认均默认“返回”。正常返回、状态过期及重连不停止采集，STOP 等 TF sync/close 完成才确认。仅点火页故意没有停止：真实点火的启动时刻不可知，按下停止不能判断真实点火一定不会发生。停止只负责停止采样。

**PA0 保留现有的 1000 ms 阻性负载配置、独立确认和故障截止。** 2026-11-29 台架测试覆盖双端烧录、LoRa 配对及启停、编码器短按、ADS1220 原始码和 TF 文件回读。2026-11-30 在负载断开时确认 PA0 逻辑电平约为 3.3 V 和 0 V；这次没有通过 ARM/FIRE 触发 1000 ms 定时脉冲。同日已把采集端烧回该正式版本，串口状态为 `MCU SIGNAL LOW`。

- [2026-11-08遥控端编码器PA5迁移](Models/CONTROLLER_ENCODER_REMAP_20261108.md)
- [2026-11-07完成PCB与合并前复核](Models/MERGE_REVIEW_20261107.md)
- [2026-11-01采集端引脚迁移](Models/ACQUISITION_PIN_REMAP_20261101.md)
- [2026-10-29硬件适配历史](Models/R8_HARDWARE_ADAPTATION_20261029.md)
- [完整R8协议、所有收发触发条件与菜单流程](Models/LORA_PROTOCOL_R8.md)
- [R8交付、测试与修改清单](Models/R8_DELIVERY.md)
- [TF 卡测力 CSV 和旧 STLOG001 格式](PROTOCOLS.md)
- [参考应用、NV分区与构建接入](Models/REFERENCE_APPLICATION.md)（硬件基础资料；R8行为以最新协议为准）
- [四线传感器两点标定与卡上存储](Models/CALIBRATION.md)

编译期参数集中在 `Common/Inc/st_project_config.h`；PCB 映射在两端的 `Core` 与 `BSP`。每套设备的32位Pair ID需不同，两端需一致；首次保存实际STM32 UID后拒绝另一设备接管。射频保持2473MHz/+12dBm/SF10/BW812.5kHz/CR4/5，CRC、高灵敏度LNA和AGC保留；STATUS每2秒。采集端PB10、遥控端PB0链路灯适配最新CAD，正常常亮、4秒慢闪、7秒快闪，驱动故障双短闪；实物引脚/极性仍待核对。

采集板直接将时间（s）和力（N）写入 TF 卡上的 CSV，可复制到 Excel 或 Underline。进入“状态与设置 → 测力配置”选择两点标定或标称法。两点标定保存到当前卡的 CAL0.BIN/CAL1.BIN，两种方法的选择、标称参数和自动置零开关保存到 NOM0.BIN/NOM1.BIN。空卡默认两点标定，换卡后重启。四线传感器的标定、手动及自动置零见[测力配置说明](Models/CALIBRATION.md)。

R7 无线与 R8 不兼容，需两端一起升级。现有导出器可继续读取包括 ADC1 和 SZR1 扩展在内的旧 STLOG001 日志。[旧 R7 协议](Models/LORA_PROTOCOL.md)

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

离线构建与检查

`python -X utf8 -B Models/run_host_tests.py`，英文加 `--english`，可通过 `HOST_CC` 指定主机编译器。另可运行 `check_link_runtime.py`、`check_reference.py`、`check_ignition_f4.py`、`validate_candidates.py`。离线 EIDE 构建脚本用 PyYAML 读取工程配置。安装 `PyYAML` 并配置 `SDK_ROOT`、`ARM_GCC_ROOT` 后，`python -X utf8 -B Models/build_reference.py --artifacts` 将稀疏 HEX 和 ELF 生成到 `dist/`。

PC0与遥控PA3均使用10k/10k电池分压及VREFINT补偿；GUI显示实际本地电池，VDDA独立用于供电有效性。F411改为8.192MHz HSE、96MHz系统时钟和PA8 MCO1 4.096MHz；ADS1220理论连续速率1976.834SPS。采集端GPIO已按2026-11-01用户明确分配迁移，遥控端保持2026-10-29契约；最终11-01采集epro2的原理图/PCB焊盘网络已匹配，实板波形、持续记录和误差仍待验证。
