# 4. 使用的工具与 AI

## 4.1 工具链

| 用途 | 工具 | 版本 / 说明 |
|---|---|---|
| 交叉编译器 | xPack GNU Arm Embedded GCC | `arm-none-eabi-gcc 15.2.1` (20251203) |
| 汇编器 / 链接器 | GNU `as` / `ld`（随工具链） | binutils 2.45.1 |
| 二进制处理 | `arm-none-eabi-objcopy` / `objdump` / `size` | 同上 |
| 模拟器 | QEMU `qemu-system-arm` | `11.1.93`，`-M mps2-an385 -cpu cortex-m3` |
| 构建 | GNU make（Linux/macOS/WSL）或 `tools/build.ps1`（Windows） | Makefile 是唯一的构建定义 |
| 演示 GIF | Python 3.12 + Pillow | `tools/record_demo.py` |
| 版本控制 | Git | |
| 解包工具 | 7-Zip 26.06（仅用于解开 QEMU 的 NSIS 安装包） | 免安装 |

工具链刻意**没有**安装在系统目录里：`tools/bootstrap-toolchain.ps1` 把它解压到
仓库的 `.tools\`（已在 `.gitignore` 中排除），因此换一台机器只需要一条命令，
也不会污染系统 PATH。选择 xPack 的免安装 zip 而不是 Arm 官方安装器，就是为了
这一点——官方安装器强制写入 `C:\Program Files` 并修改 PATH。

**没有使用**的东西（题目明确要求）：

* 没有厂商 SDK / HAL：所有寄存器地址都在 `src/mps2_an385.h` 里手写，来自
  ARM MPS2 文档与 ARMv7-M 架构手册。
* 没有 CMSIS：`SystemInit`、向量表、`NVIC`/`SysTick` 访问全部自己写。
* 没有 IDE：全程命令行 + Makefile。
* 没有 RTOS：裸机单线程，`main()` 之后直接进入 `fatal_halt()`。
* 没有半主机：`-nostdlib`，自己实现 `printf`，QEMU 侧显式
  `-semihosting-config enable=off`。

## 4.2 复现步骤

```bash
# Linux / macOS / WSL
sudo apt install gcc-arm-none-eabi qemu-system-arm make   # 或 brew install
make            # 构建
make run        # 构建并在 QEMU 中运行
```

```powershell
# Windows（本仓库自带工具链下载）
tools\setup-toolchain.cmd     # 一次性下载 gcc + qemu + git 到 .tools\
tools\build.ps1               # 等价于 make
tools\run.ps1                 # 等价于 make run
python tools\record_demo.py   # 重新生成 docs\images\demo.gif
```

## 4.3 AI 使用说明

本题允许使用 AI。实际使用方式如下，如实记录：

**使用的 AI**：DeepSeek Harness（agent 模式，模型 `deepseek-flash`）。

**AI 承担的工作**

* 读题并拆解出 E1 的硬性约束（自写链接脚本/向量表/复位程序、无 SDK、
  无半主机、至少两种独立判定）；
* 起草启动代码、链接脚本、UART 驱动与 `printf`；
* 提出并比较了若干"模拟器 vs 真实芯片"的候选判据（SysTick CALIB、
  AHB GPIO 回读、MPU 能力、周期预算、DWT 地址译码），最后保留三条；
* 调试工具链与 QEMU 的使用问题（下载、参数、ELF 装载）；
* 起草本文档。

**人工承担的工作**

* 环境搭建与运行、把每一步实测输出贴回对话；
* **逐条核对判据的物理依据**：例如"两条指令不可能在 2 个周期内执行完"、
  "QEMU 的 SCS 只译码 4 KiB"、"QEMU 用 unimplemented device 覆盖保留区"，
  这些结论都回到 QEMU 源码（`hw/arm/mps2.c`、`hw/timer/armv7m_systick.c`）
  与 ARMv7-M 架构手册确认过，没有直接采信 AI 的说法；
* 否掉了 AI 最初提出的两个方案（见 `05-failed-attempts.md`）；
* 最终复核 `objdump` 反汇编与串口原始输出。

**AI 出错并被人纠正的记录**

见 `05-failed-attempts.md` 的 5.1~5.3。AI 最初提出的两个判据都经不起验证：

1. **"QEMU 的 cortex-m3 没有 MPU"** —— 查 QEMU 源码本来就能否定，实测更直接：
   `MPU_TYPE` 读出 `0x00000800`，`ENABLE` 也能锁存。判据作废。
2. **"用 `SYST_CALIB` 当指纹"** —— `hw/timer/armv7m_systick.c` 的注释明说 QEMU
   永远返回理论正确值，且 `hw/arm/mps2.c` 自己承认参考时钟"文档没说、随手定的
   1 MHz"，所以它不能用来判断真假。

这两条都是**先查源码、再看实测**之后删掉的，不是"凭感觉"删的。最终保留的三个
判据（执行速率、调试扩展语义、地址译码）都经过实测确认在 QEMU 上确实给出
"模拟器"的结论。

> 提交要求中的"3 张真实 AI 交流截图"见 README 最后一节。
