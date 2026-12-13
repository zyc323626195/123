# MPS2-AN385 Cortex-M3 裸机固件：模拟器 / 真实芯片判定

2026 年实验室技术考核 **嵌入式 E1**（Quarkslab）实现。

在 QEMU 的 `mps2-an385`（ARM Cortex-M3）上，用**手写的链接脚本、异常向量表和
复位程序**实现一个裸机固件：没有厂商 SDK/HAL/CMSIS、没有 IDE、没有 RTOS、
没有半主机（semihosting），只通过板载 UART 输出。

固件的任务是**判断自己跑在模拟器上还是真实芯片上**，并打印三种互相独立检查的
全部原始读数。

```
==============================================================
 VERDICT: EMULATOR (QEMU)
==============================================================
```

![运行演示](docs/images/demo.gif)

> 动图由 `tools/record_demo.py` 抓取 QEMU `-serial stdio` 的**真实输出**后逐行
> 回放生成；文字内容与串口日志完全一致（原始日志：
> [`docs/console-output.txt`](docs/console-output.txt)）。

---

## 一、三个独立检查

| # | 检查 | 机制 | 实测（QEMU） | 真实 AN385 预期 |
|---|---|---|---|---|
| 1 | **执行速率** | SysTick 计时 × 指令条数，算 IPC | IPC = **3.022**，5 次采样抖动 33.5% | IPC ≈ 0.5，抖动 0% |
| 2 | **调试扩展** | `DEMCR`/`DWT_CTRL` 是否可读写锁存、`DWT_CYCCNT` 是否计数 | 写全部被丢弃，`CYCCNT` 恒为 0 | 三项锁存并递增 |
| 3 | **地址译码** | 未映射地址必须产生 `BusFault` | `0x10000000`、`0x40030000` 静默读回 0 | 精确 BusFault + BFAR |

**为什么"不可能"**：ARMv7-M 是单发射顺序执行核，**每个时钟周期最多退休一条
指令**。测到 3.022 IPC，等于这条指令流在 25 MHz 的时钟下跑了 3 倍速——物理上
不成立。第二、三项则说明模型根本没实现调试扩展，也不按"未译码即总线错误"的
规则走。

判据的完整推导、原始寄存器值、以及**两个被实测证伪后删掉的判据**，见
[`docs/02-detection.md`](docs/02-detection.md) 与
[`docs/05-failed-attempts.md`](docs/05-failed-attempts.md)。

每个检查的结论都连同原始数值一起打印，可以脱离固件的"意见"自行审计：

```
   [CHECK 2] debug extension probe (DEMCR / DWT)
      raw  DEMCR before                   = 0x00000000
      raw  DEMCR after (|TRCENA)          = 0x00000000
      raw  DWT_CTRL after (|CYCCNTENA)    = 0x00000000
      raw  DWT_CYCCNT after busy loop     = 0x00000000
      TRCENA latched      = no
      CYCCNTENA latched   = no
      CYCCNT running      = no
      -> debug block absent: writes dropped, counter frozen
```

---

## 二、快速开始

```bash
# Linux / macOS / WSL
sudo apt install gcc-arm-none-eabi qemu-system-arm make    # 只需一次
make        # 构建
make run    # 构建并在 QEMU 中运行（Ctrl-A X 退出）
```

```powershell
# Windows
tools\setup-toolchain.cmd   # 一次性下载 gcc + qemu + git 到 .tools\（约 580 MB）
tools\build.ps1             # 等价于 make
tools\run.ps1               # 等价于 make run
python tools\record_demo.py # 重新生成 docs\images\demo.gif
```

`make run` 实际执行的命令：

```bash
qemu-system-arm -M mps2-an385 -cpu cortex-m3 -nographic -serial mon:stdio \
                -semihosting-config enable=off -no-reboot \
                -kernel build/firmware.elf
```

构建产物：`build/firmware.elf`（本仓库也直接提交了一份，见
[`prebuilt/firmware.elf`](prebuilt/firmware.elf)）、`.bin`、`.hex`、`.map`、
`.dis`（反汇编）。

运行环境实测版本：GCC 15.2.1 / binutils 2.45.1 / QEMU 11.1.93。

---

## 三、工程结构

```
.
├── Makefile                  # 唯一构建定义：make / make run / make size
├── linker/mps2_an385.ld      # 手写链接脚本（4 MiB SSRAM1 代码区 + 4 MiB RAM）
├── src/
│   ├── startup.s             # 手写异常向量表 (16+32) 与 Reset_Handler
│   ├── mps2_an385.h          # 手写寄存器定义（无 CMSIS / 无厂商头文件）
│   ├── uart.c/.h             # CMSDK APB UART0 轮询驱动（无半主机）
│   ├── console.c/.h          # 自己实现的 printf（不用 newlib）
│   ├── faults.c/.h           # 异常入口、故障解码、可恢复的单次访问探测
│   ├── detection.c/.h        # 三个判定检查 + 环境指纹
│   └── main.c                # 启动跟踪、调用检查、给出结论
├── docs/
│   ├── 01-startup.md         # 启动过程：向量表、搬运、清零、链接脚本
│   ├── 02-detection.md       # 三个检查的原理、判据、预期值、局限
│   ├── 03-run-results.md     # 实测 vs 预期（含原始数值表）
│   ├── 04-tools-and-ai.md    # 工具链、复现步骤、AI 使用说明
│   ├── 05-failed-attempts.md # 试错记录：被判据淘汰的方案
│   ├── console-output.txt    # 一次真实运行的完整串口输出
│   └── images/demo.gif       # 演示动图（由真实输出生成）
├── prebuilt/firmware.elf     # 提交的 ELF
└── tools/                    # 构建/运行/录屏/工具链下载脚本
```

---

## 四、启动过程（摘要）

1. 硬件复位：`MSP = vector[0] = 0x20400000`，`PC = vector[1] = Reset_Handler`；
2. `Reset_Handler` 先重设 SP（QEMU 的 `-kernel` **不会**装载 MSP，见
   `docs/05-failed-attempts.md` 5.7）；
3. 把 `.data` 从代码区的 LMA 搬到 RAM 的 VMA；
4. `.bss` 清零；
5. `bl SystemInit`（本工程里就是 UART 初始化）→ `bl main`；
6. `main` 不返回；若返回则进死循环，而不是跑飞。

向量表 16 个架构异常 + 32 个外部中断，全部手写；`.isr_vector` 用 `KEEP()` 固定在
镜像最前面 `0x00000000`。

---

## 五、提交要求对照

| 要求 | 位置 |
|---|---|
| 源码 | `src/`、`linker/` |
| Makefile 工程，`make run` 可构建并运行 | `Makefile`（Windows 用 `tools/build.ps1`、`tools/run.ps1` 等价实现） |
| ELF 文件 | `prebuilt/firmware.elf` |
| 启动过程说明 | [`docs/01-startup.md`](docs/01-startup.md) |
| 检查原理 + 实测/预期值 | [`docs/02-detection.md`](docs/02-detection.md)、[`docs/03-run-results.md`](docs/03-run-results.md) |
| 失败的尝试 | [`docs/05-failed-attempts.md`](docs/05-failed-attempts.md) |
| 使用的工具与 AI | [`docs/04-tools-and-ai.md`](docs/04-tools-and-ai.md) |
| 运行演示 GIF | 本文顶部的 `docs/images/demo.gif` |
| AI 交流截图 | 本文最后一部分 |

---

## 六、AI 交流截图

> 本工程在实现过程中使用了 DeepSeek Harness（agent 模式）。下面三张截图记录了
> 真实的判断过程：**AI 提出的两个判据如何被实测证伪、最终三个判据如何确定**。
> 截图为本人在开发时对对话界面的真实截屏。

<!-- 把三张截图放到 docs/images/ai/ 下并替换下面的路径即可 -->
| 1. 提出"MPU 能力"判据 | 2. 实测证伪 + 转向调试扩展 | 3. 确定三判据并跑通 |
|---|---|---|
| ![ai-1](docs/images/ai/ai-1.png) | ![ai-2](docs/images/ai/ai-2.png) | ![ai-3](docs/images/ai/ai-3.png) |

---

## 七、发布到 GitHub

```bash
git remote add origin https://github.com/<你的账号>/cortex-m3-baremetal-mps2.git
git branch -M main
git push -u origin main
```

仓库需要设为 **public**（题目要求考核人员可访问）。`.gitignore` 已排除
`.tools/`（本地工具链约 2.4 GB）与 `build/`，提交体积只有几 MB。

## 八、许可

代码为本次考核原创，可自由参考。
