# Models

## 常用入口

| 目的 | 文件 |
| --- | --- |
| 查手持端菜单与日常测力操作 | [操作手册](../docs/SwiftThrust-采集卡操作手册.docx)、[点火输出](../docs/点火输出.md) |
| 查卡上标定参数与示例配置 | [标定说明](CALIBRATION.md)、[ZNHM-IIX-50 示例配置](ZNHM-IIX-50/NOM0.BIN) |
| 查当前硬件与运行入口 | [双板参考应用](REFERENCE_APPLICATION.md) |
| 查 CSV 列定义或读取旧日志 | [日志规范](../PROTOCOLS.md)、[旧日志导出器](export_stlog.py) |
| 执行离线验证 | [主机回归](run_host_tests.py)、[目标编译](build_reference.py) |

## 硬件与验证记录

2026-11-08遥控端编码器A已迁至PA5/TIM2_CH1 AF2；B仍为PA1，详见[迁移与验证报告](CONTROLLER_ENCODER_REMAP_20261108.md)。`check_controller_encoder.py`执行实际MSP/GPIO函数的主机模型，已纳入中文/英文主机回归。

最新完成PCB的检查见[2026-11-07合并前复核](MERGE_REVIEW_20261107.md)：MCU引脚84/84匹配，双端回归与ARM编译通过；`SENSOR_IN1/2`外部针序已更新，记录在参考应用文档。11-07快照与比较结果单独归档，不覆盖旧CAD证据。

本目录包含离线回归、硬件契约、日志导出工具和交付证据。当前版本入口见 [REFERENCE_APPLICATION.md](REFERENCE_APPLICATION.md) 与 [2026-11-01引脚迁移报告](ACQUISITION_PIN_REMAP_20261101.md)。`reference_pins.csv`为当前双板引脚契约，采集端新分配来自用户设计目标；`hardware_*_20261029.json`是历史快照，`hardware_acquisition_20261031_observed.json`是尚未修改引脚的CAD实际数据。最终11-01 epro2已通过84项原理图/PCB焊盘网络匹配，证据为`hardware_acquisition_20261101_final.json`及比较报告。

主机测试：`run_host_tests.py`（英文加`--english`）、`check_link_runtime.py`、`check_reference.py`、`check_ignition_f4.py`、`check_ads1220_capture.py`、`check_hardware_contract.py`（历史CAD）、`check_acquisition_pinmap.py`、`validate_candidates.py`。目标编译：`build_reference.py --artifacts`。导出日志：`export_stlog.py <BIN> <新CSV>`，兼容历史双通道及ADS1220单通道STLOG001。

文件名带v0.1、20261024或历史评审时间的资料保留为历史依据，不定义当前硬件。所有模型测试都不代替实物电气、射频、持续吞吐或执行输出安全验证。
