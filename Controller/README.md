# Controller ReferenceApp（STM32G071KBT6）

正式入口为 `Core/Src/reference_main.c`，EIDE 目标为 `ReferenceApp`。硬件契约以2026-10-29的Controller epro2为历史基础，编码器A按2026-11-08用户指定分配迁至PA5；旧CAD快照不改写。内部 HSI16 提供 16 MHz SYSCLK/HCLK/PCLK；SPI1 分频 4，4 MHz；USART1 为 115200 8N1；I²C1 使用 HSI16 和 `0x00303D5B`，标称约 100 kHz，实际边沿/频率须上板测量。

| 功能 | GPIO / 外设 |
|---|---|
| LoRa SCK/MISO/MOSI | PB3/PB4/PB5，SPI1 AF0 |
| LoRa CS/BUSY/DIO1/NRESET | PA15/PB7/PB6/PA8 |
| OLED SCL/SDA | PB8/PB9，I²C1 AF6，开漏，无内部上拉；模块外部上拉 |
| 编码器 A/B/按下 | PA5（12脚）/PA1（8脚），TIM2_CH1/CH2 AF2；PA2 低有效，消抖与长短按保留；PA0释放 |
| 本地电池 | PA3 / ADC1_IN3，10kΩ + 10kΩ，100nF |
| 链路灯 | PB0，高有效 |
| USART1 TX/RX | 实体 PA11[PA9] / PA12[PA10]，22/23 脚；逻辑 PA9/PA10 AF1 |
| SWD | PA13/PA14 |

`HAL_MspInit` 设置 `SYSCFG_CFGR1.PA11_RMP` 和 `PA12_RMP`。根据 [ST RM0444](https://www.st.com/resource/en/reference_manual/rm0444-stm32g0x1-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)，实体 PA11/12 由逻辑 GPIO PA9/10 控制，原 PA9/10 引脚转为模拟模式。保留 UCPD dead-battery strobe；串口 IRQ、收发队列及协议保持原有路径。

ADC 每 100 ms 先测 VREFINT 算出 VDDA，再测 PA3。ADC 时钟 PCLK/2 = 8 MHz，160.5 周期采样，通道通过可配置序列的 `ADC_REGULAR_RANK_1` 切换。中断只保存结果，主循环换算电池电压 `code × VDDA × 2 / 4095`，用 1/4 IIR 滤波；超时、错误、越界、失效或陈旧 VDDA 会使电池读数无效。电池分压契约独立于采集板配置。

0.96 寸 SSD1306 使用 128×64 像素。主菜单和任务页采用双列，顶栏显示两端电池电压到毫伏，以及链路状态。采集端状态过期时电压显示为 `--`。传感器标定保留四行全屏编辑。UART `STATUS` 单独报告本地 VDDA。

候选 IOC 同步 PA5/PA1 编码器、PA3 与 PA11/12 重映射；真实固件来源仍为 ReferenceApp。编码器保持TIM2硬件TI12、Prescaler=0、Period=65535、双通道上拉/上升沿/直接输入/不分频、IC1Filter=IC2Filter=8；按键仍为30ms去抖/800ms长按。`BSP/Inc/st_controller_bsp.h` 是历史未绑定接口草案，不参与 ReferenceApp。NV page62/page63 和升级边界不变。验证记录见[编码器迁移报告](../Models/CONTROLLER_ENCODER_REMAP_20261108.md)。

## 无屏诊断

OLED 断开时，编码器短按请求一次 LoRa 链路查询。两端稳定连接时链路灯常亮。遥控端接收短按后，采集端收到查询后，各自的链路灯短暂熄灭一次。失联和射频故障仍由各自的闪烁节奏指示。

串口使用 115200 8N1，命令以换行结束。每次 `STATUS` 后留约一秒供诊断输出窗口恢复。

| 遥控端命令 | 用途 |
|---|---|
| `STATUS` | 查看连接、按键计数、最近一次查询编号和回包 |
| `LINK TEST` | 查询采集端状态并验证采集端链路灯 |
| `CAPTURE START` / `CAPTURE STOP` | 通过 LoRa 开始和结束纯采集 |

在采集端用 `STATUS` 查看实时原始码和采样率。停止并关闭日志后，可用 `LOG CHECK` 核对本次上电最后一份测力 CSV 的字节数、表头和首尾样本。
