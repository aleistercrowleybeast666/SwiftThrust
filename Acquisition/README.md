# Acquisition

STM32F411RCT6 + ADS1220 单通道采集端。正式入口为 `Core/Src/reference_main.c`，EIDE 目标为 `ReferenceApp`。8.192MHz HSE生成96MHz系统时钟，PA8 MCO1输出4.096MHz；SPI1 PB3/PB4/PB5 AF5、PB6 CS，通过PA15 EXTI15/DMA获取24位AIN1-AIN2原始码，SDIO/FatFs 直接将相对时间（s）和力（N）写入 `DATA_000000.CSV` 等文件。PB10为链路LED，PA4～PA7为电量LED，PA9为TF检测，USART2 PA2/PA3为调试串口；PC5不作ADC复位。新GPIO按用户明确分配，最终11-01 epro2原理图/PCB焊盘网络已匹配。[TF 日志格式](../PROTOCOLS.md)

测力换算需要有效的系数和零点。两点法可读取当前卡的有效标定，标称法需要完成置零；满足条件后，采集板将时间和力写入 CSV。日志和标定使用卡上文件，配对仍使用 STM32F411xC/xE 共有的 Flash sector 2/3。SDIO 使用外设流控 DMA。[操作手册](../docs/SwiftThrust-采集卡操作手册.docx) · [双板硬件契约](../Models/REFERENCE_APPLICATION.md) · [标定](../Models/CALIBRATION.md) · [交付报告](../Models/ACQUISITION_PIN_REMAP_20261101.md) · [STM32F411 参考手册](https://www.st.com/resource/en/reference_manual/rm0383-stm32f411xce-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)

通过调试串口发送 `STATUS` 可读取最新有效的推力原始码、DRDY 速率和 TF 状态。`LOG CHECK` 在纯采集停止后回读最近一次已关闭的文件。
