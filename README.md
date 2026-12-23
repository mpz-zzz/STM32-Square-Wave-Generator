# STM32 数字可调方波发生器

用三组按键分别调节频率、占空比和幅值，黑色按键控制输出。STM32F103C8T6 的 TIM1 决定方波时序，MCP41010 设置高电平参考电压，模拟开关在参考电压和地之间切换，经过缓冲后从 BNC 输出。

![实物正面，左侧为 OLED 和启停键，右侧为三组调节键](Images/Product-Front.jpg)

正面照片中，OLED 显示频率 670.004 Hz、周期 1.493 ms、占空比 20.0%，幅值设定为 5.0 V。频率和周期按定时器计数值换算，幅值是设定值。

[下载实物固件](https://raw.githubusercontent.com/mpz-zzz/STM32-Square-Wave-Generator/main/HEX/STM32-Square-Wave-Generator.hex) · [Keil 工程](Firmware/MDK-ARM/方波发生器.uvprojx) · [四页原理图](Hardware/Schematic.pdf) · [嘉立创EDA工程](Hardware/STM32-Square-Wave-Generator.epro2)

## 上电与操作

1. 通过 USB-C 接入 5 V 电源。上电后屏幕显示 OFF，先确认参数，再按黑键开启输出。
2. 面向 OLED，右侧三排按键从上到下分别控制频率、占空比和幅值。红键增加，蓝键减小，长按可加速。
3. 停止调节约 4 秒后，程序将有变化的参数写入 Flash。重新上电后恢复参数，输出仍保持关闭。

| 从上到下 | 红键 ＋ | 蓝键 − | 软件设置范围 |
| --- | --- | --- | --- |
| 频率 | KEY2 · PA0 | KEY3 · PA1 | 1 Hz～1 MHz |
| 占空比 | KEY4 · PA2 | KEY7 · PB1 | 0～100% |
| 幅值 | KEY6 · PB0 | KEY5 · PA3 | 0～5.0 V，步进 0.1 V |

黑键为 KEY8，连接 PB10。原理图中 PA3 和 PB1 的减键网络名与固件功能交叉，上表按 PCB 按键位置及 [ScanButtons](Firmware/Core/Src/main.c) 的实际映射列出。

## 背面电路与输出波形

| 背面器件与接口 | 示波器实测 |
| :---: | :---: |
| [![背面电路，右侧为 USB-C，底部为 BNC](Images/Product-Back.jpg)](Images/Product-Back.jpg) | [![示波器方波，读数为 183.999 Hz](Images/Oscilloscope.jpg)](Images/Oscilloscope.jpg) |
| 右侧为 USB-C 供电口，下方为 BNC 输出口 | CH1 读数为 183.999 Hz，时基为 2.5 ms/格 |

示波器照片和首页的面板照片对应不同频率，不能配对计算误差。表中给出的是软件设置范围，实测波形还受频率、负载和模拟输出级影响。

以 5 V 为基准时，数字电位器最大码 255 对应的理想抽头电压约为 4.98 V。输出串联 49.9 Ω 电阻，用高阻输入观察时分压较小，接 50 Ω 负载时理想端电压约为高阻时的一半。对比波形时请同时记录端接方式。

## 编译与烧录

- 工程配置为 Keil µVision 5、Arm Compiler 6.12、Keil STM32F1xx_DFP 2.4.0。打开 [方波发生器.uvprojx](Firmware/MDK-ARM/方波发生器.uvprojx)，选择唯一目标 `方波发生器`，执行 Rebuild。
- 使用 8 MHz 外部晶振，系统时钟 72 MHz，PA8 输出 TIM1_CH1。OLED 通过 I²C1 连接 PB6 和 PB7，工程启用 `WAVE_OLED_SH1106=1`。
- 构建产物位于 `Firmware/Debug/MDK-ARM/方波发生器.hex`。也可以直接下载 [STM32-Square-Wave-Generator.hex](HEX/STM32-Square-Wave-Generator.hex)，通过 SWD 烧录到 STM32F103C8T6。
- Flash 最后 2 KiB（`0x0800F800–0x0800FFFF`）用于参数存储。整片擦除会清空这些参数。

## 打板与装配

[Gerber 生产包](Hardware/Gerber.zip) · [BOM 物料表](Hardware/BOM.xlsx) · [CPL 坐标表](Hardware/CPL.xlsx)

| [顶层走线](Hardware/PCB/PCB-Top.png) | [底层走线](Hardware/PCB/PCB-Bottom.png) |
| :---: | :---: |
| ![PCB 顶层](Hardware/PCB/PCB-Top.png) | ![PCB 底层](Hardware/PCB/PCB-Bottom.png) |

BOM 按 37 类物料列出 76 个位号，与坐标表逐一对应。其中 60 个为底层贴片元件。部分通用元件未指定供应商料号，采购时请核对封装和规格。

两颗指示灯和复位按键在原理图中使用功能标注，生产表中使用标准位号。查找器件时可按下表对应。

| 原理图及板上标注 | BOM 与坐标表位号 | 器件 |
| --- | --- | --- |
| `3.3V` | LED1 | 3.3 V 指示灯 |
| `LED20.5A限流` | LED2 | USB-C 附近的指示灯 |
| `RESET` | SW1 | 复位按键 |

## 工程来源

固件基于 Joseph Mbode 的 [STM32 Timer PWM 示例](https://github.com/Josephulrich/stm32-timer-pwm) 开发。原示例说明为 “This project is provided for educational and experimental purposes.” 本仓库暂未为原创部分指定开源许可证。STM32 HAL 和 CMSIS 随附的许可文件保留在 [Drivers](Firmware/Drivers) 各组件目录中。
