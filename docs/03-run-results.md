# 3. 运行结果：实测值与预期值

本文件记录**本机真实跑出来**的东西。所有数字都来自
`build/console.log`（原始串口输出，完整副本见 `docs/console-output.txt`），
以及 `build/firmware.map` / `arm-none-eabi-size`。

## 3.1 环境

| 项 | 值 |
|---|---|
| 编译器 | xPack GNU Arm Embedded GCC 15.2.1 (20251203) |
| binutils | GNU ld 2.45.1 |
| 模拟器 | QEMU emulator 11.1.93 (`-M mps2-an385 -cpu cortex-m3`) |
| 宿主机 | Windows, x86_64 |
| 构建命令 | `tools\build.ps1`（等价于 `make`） |
| 运行命令 | `tools\run.ps1`（等价于 `make run`） |

## 3.2 镜像概况

```
Memory region         Used Size  Region Size  %age Used
            CODE:        8448 B         4 MB      0.20%
             RAM:        8224 B         4 MB      0.20%

   text    data     bss     dec     hex  filename
   8444       4    8220   16668    411c  build/firmware.elf
```

* `.isr_vector` 大小 `0xC0` = 192 字节 = 16 个架构异常 + 32 个外部中断；
* 向量表第 0 个字 = `0x20400000`（初始 MSP = RAM 顶端），第 1 个字 =
  `0x00000f31`（`Reset_Handler`，bit0=1 表示 Thumb），第 3 个字 =
  `0x00000c5d`（`HardFault_Handler`），IRQ 项全部指向 `0x00000ce3`
  （`Default_Handler`）；
* `.data` 的 VMA = `0x20000000`，LMA = `0x000020a4`（在代码区内），所以启动时
  必须搬运；
* `arm-none-eabi-objdump -d build/firmware.elf | grep -i bkpt` **无输出**，
  即镜像里没有半主机调用。

## 3.3 三个检查：实测 vs 预期

| 检查 | 读到的原始值（QEMU 实测） | 真实 AN385 预期 | 结论 |
|---|---|---|---|
| CHECK 1 执行速率 | `SYST_CALIB=0x0000270f`(TENMS=9999 → 1 MHz)<br>5 次采样 `3535 2708 2677 2678 2647` ticks<br>最好一次 = 66,175 SYSCLK 周期<br>**IPC = 3.022**，抖动 **33.54%** | IPC ≈ 0.5（`SUBS`+`BNE` = 4 周期/迭代），<br>5 次采样应当完全一致（抖动 0%） | 模拟器 |
| CHECK 2 调试扩展 | `DEMCR`=0x00000000（写 TRCENA 无效）<br>`DWT_CTRL`=0x00000000（写 CYCCNTENA 无效）<br>`DWT_CYCCNT`=0x00000000（忙循环后仍为 0） | `DEMCR.TRCENA` 锁存、`DWT_CTRL.CYCCNTENA` 锁存、<br>`DWT_CYCCNT` 单调递增（非 0） | 模拟器 |
| CHECK 3 地址译码 | `0x10000000` 读回 `0x00000000`，**无故障**<br>`0x40030000` 读回 `0x00000000`，**无故障** | 两处均未译码 → 精确 `BusFault`，<br>`CFSR.BFARVALID=1`、`BFAR` = 探测地址 | 模拟器 |
| 指纹（不参与判定） | `CPUID=0x410fc231`、`VTOR=0`、`CCR=0x00000200`、<br>`ICTR=0`、`MPU_TYPE=0x00000800`、`UART CTRL=0x3`、<br>`BAUDDIV=0x0e`、AHB GPIO 写 A5A5A5A5 读回 0 | 见 QEMU 源码与 ARM 文档（本工程无实体板） | — |

最终判定：

```
==============================================================
 VERDICT: EMULATOR (QEMU)
==============================================================
```

> SUM 表里的 `0xFFFFFFFF` 是**哨兵值**：表示"该检查在这一侧没有有意义的数值"
> （例如地址译码在真实片上应当是"访问直接 fault"，没有数据可读）。

## 3.4 完整串口输出

原始日志：[`build/console.log`](../build/console.log)（构建产物，不入库）与
[`docs/console-output.txt`](console-output.txt)（入库副本）。

演示动图（由这段**真实输出**逐行回放生成，不是手写的假画面）：

![运行演示](images/demo.gif)

生成方式：`python tools/record_demo.py`——它启动 QEMU、抓取 `-serial stdio`
的原始字节，再用 Pillow 把文本逐行渲染成 GIF。文字内容与串口完全一致。

## 3.5 启动过程的可观测证据

```
[BOOT] reset vector table @ 0x00000000
[BOOT] initial MSP  = 0x20400000 (top of RAM)
[BOOT] .data        = 0x20000000..0x20000004  (load image 0x000020a4)
[BOOT] .bss         = 0x20000004..0x2000001c  (zeroed)
[BOOT] .text ends   = 0x00000f70
[BOOT] SCB_VTOR     = 0x00000000
[BOOT] UART0        = 0x40004000, BAUDDIV=14 (115200 baud)
[BOOT] semihosting  : not used (no BKPT 0xAB in this image)
```

* `.data`/`.bss` 的地址与链接脚本、map 文件完全一致 → 搬运与清零循环生效；
* `SCB_VTOR = 0` → 没有重定位向量表，硬件确实从 `0x0` 取向量；
* `UART CTRL = 0x3` → TXEN|RXEN 已置位，`BAUDDIV = 14`
  （25 MHz / (16 × 115200) = 13.56 → 14）。

## 3.6 一个值得单独说的发现

`MPU_TYPE` 读出来是 **`0x00000800`**，也就是说 QEMU 的 cortex-m3 **实现了
8 区域 MPU**。我原以为它是"没有 MPU 的 M3"，并把这个当成了第一个判据——
**实测直接把它否掉了**。详见 `05-failed-attempts.md`。
