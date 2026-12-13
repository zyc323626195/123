# 5. 失败的尝试与取舍记录

这道题真正的难点不是写启动代码，而是**找出真的能区分模拟器与真实芯片的判据**。
下面每一条都是真实发生过的：先提出、再验证、最后被保留或被删。

## 5.1 第一个被判据淘汰的想法：MPU 能力探测

**原始想法**（也是 AI 最初给的方案）：Cortex-M3 的 MPU 是可选组件，没实现 MPU
的核 `MPU_TYPE.DREGION == 0` 且 `MPU_CTRL.ENABLE` 无法置位。QEMU 的 cortex-m3
大概没有 MPU，所以这能一步定案。

**实测结果**（`docs/console-output.txt`）：

```
raw  MPU_TYPE      = 0x00000800     <- 8 个区域!
raw  MPU_CTRL      = 0x00000005     <- 写完 0x5 能读回
```

QEMU **实实在在实现了一个 8 区域 MPU**，`ENABLE` 位也能锁存。这个判据不但无效，
还把结论带向了"真实芯片"。当场删掉，`MPU_TYPE` 降级成指纹区的一行信息。

**教训**：不要凭"模拟器肯定很简陋"去猜。凡是判据，必须先查实现（这里查
`hw/intc/armv7m_nvic.c` 与 `hw/arm/mps2.c`），再用实测确认。

## 5.2 第二个被淘汰的想法：SysTick CALIB 当指纹

**原始想法**：真实芯片的 `SYST_CALIB.TENMS` 常因为集成错误而与实际参考时钟
不一致（ARM KA001325），这是很好的"指纹"。

**查源码后发现**（`hw/timer/armv7m_systick.c`）：

```c
case 0xc: /* SysTick Calibration Value */
    /* In real hardware it is possible to make this register report a
       different value ... We don't model that ... and instead always report
       the theoretical correct value */
```

QEMU 永远返回"理论正确值"，所以它不能用来判断真假。更关键的是，
`hw/arm/mps2.c` 里的注释直接说明参考时钟是**拍脑袋定的**：

```c
/*
 * The Application Notes don't say anything about how the
 * systick reference clock is configured. (Quite possibly
 * they don't have one at all.) This 1MHz clock matches the
 * pre-existing behaviour that used to be hardcoded in the
 * armv7m_systick implementation.
 */
#define REFCLK_FRQ (1 * 1000 * 1000)
```

既然连 QEMU 自己都说"AN 文档没说"，那"真实板子必然是 25 MHz"就只是猜测，
判据不成立。

**但 CALIB 仍然有用**——不是用来判真假，而是用来**自校准**：固件读出
`TENMS = 9999`，据此算出参考时钟 1 MHz，再把 tick 换算成 SYSCLK 周期。
这样 CHECK 1 不需要假设任何频率。

## 5.3 第三个被淘汰的想法：AHB GPIO 回读

QEMU 的 `mps2.c` 里明写着没有实现 AHB GPIO：

```c
for (i = 0; i < 4; i++) {
    static const hwaddr gpiobase[] = {0x40010000, 0x40011000,
                                      0x40012000, 0x40013000};
    create_unimplemented_device("cmsdk-ahb-gpio", gpiobase[i], 0x1000);
}
```

于是想用"写模式 → 回读"判真假。放弃原因：CMSDK AHB GPIO 的 `DATA` 在真实硬件上
读回的是**输入引脚状态**，写 `0xA5A5A5A5` 之后能读回什么取决于板上的外部电路，
"真实片的预期值"无法从文档确定 → **不可证伪**。只保留为指纹。

## 5.4 被实测改写的判据：DWT / 地址译码

**原始想法**：`0xE0001000`（DWT_CTRL）在 SCS 的 4 KiB 窗口之外，QEMU 没有映射，
直接读应该触发总线错误；真实 M3 有 DWT 可以正常读。于是写了一个"可恢复故障探测"
——HardFault 处理程序改压栈 PC 跳过故障指令再返回。

**实测结果**：

```
probe 0xe0001000 (DWT_CTRL) -> read completed, value = 0x00000000
```

**没有故障**。QEMU 对未映射地址不产生总线错误，读回 0。而且写 `DEMCR`、写
`DWT_CTRL` 也全部被丢弃（读回仍是 0）。于是判据从"会不会炸"改成"寄存器语义
是否正确"：真实 M3 的 `DEMCR.TRCENA`/`DWT_CTRL.CYCCNTENA` 是**可读写的锁存器**，
`DWT_CYCCNT` 会一直跑；QEMU 三项全否。这个判据更稳——它不依赖故障路径。

同样的实测还发现：`0x10000000`、`0x40030000` 这些未映射/保留地址，QEMU 也全部
静默读回 0。真实硅片上这必须报 `BusFault`，于是它成了 CHECK 3。

**副产品**：可恢复故障探测的代码仍然保留。它在 QEMU 上不触发（因为不报错），
但在真实硬件上会走另一条分支（打印 `BUS FAULT (recovered)` 与 CFSR/BFAR）——
两种环境都能给出结论，而不是硬编码某一种。

## 5.5 汇编器报错：`.size` 放在了标签之前

第一版 `startup.s`：

```asm
    .global g_vectors
    .type   g_vectors, %object
    .size   g_vectors, . - g_vectors   ; <- 此时 g_vectors 还没定义
g_vectors:
```

`. - g_vectors` 引用了尚未定义的符号，汇编直接报错。改成表尾再算：

```asm
g_vectors:
    ... 16 个异常 + 32 个外部中断 ...
    .size   g_vectors, . - g_vectors
```

## 5.6 链接脚本：一开始按"闪存 + RAM"写

最初假设 `0x00000000` 是不可写的 Flash（大多数 STM32 工程如此），把 `.text` 的
LMA 放在那里、`.data` 再搬到 RAM。

查 MPS2 AN385 的板级映射后修正：`0x00000000` 是 **ZBT SSRAM1**，是可写 RAM，
镜像**就地执行**。所以 `.text` 的 VMA = LMA = `0x0`，只有 `.data` 需要从代码区
搬到 `0x20000000` 的 SSRAM2/3。如果按 Flash 语义写，`.data` 的 `LOADADDR`
会落到一个"读不到"的位置，启动搬运循环会读总线错误。

## 5.7 QEMU 不会从 `vector[0]` 装载 MSP

真实 Cortex-M3 复位时硬件自动做 `MSP = vector[0]`、`PC = vector[1]`。
但 QEMU 用 `-kernel firmware.elf` 启动时**只设置 PC**：

```c
/* hw/arm/boot.c, do_cpu_reset() */
if (!info->is_linux) {
    uint64_t entry = info->entry;
    ...
    cpu_set_pc(cs, entry);        /* 只有 PC，没有 MSP */
}
```

`cpu_reset()` 之后 MSP 并不是向量表第 0 个字。因此 `Reset_Handler` 一开始就
显式重设 SP：

```asm
Reset_Handler:
    ldr r0, =_estack
    mov sp, r0
```

这不是"多余的一行"——在 QEMU 上它是必需的，否则第一条 `bl` 就会毁掉内存。
这个差异本身也说明了"模拟器 ≠ 芯片"。

## 5.8 环境层面的坑（不属于固件）

* 本机初始**没有任何**工具链：`arm-none-eabi-gcc`、`qemu-system-arm`、`make`、
  `git` 全部缺失；
* 单连接下载被限速到约 13 KB/s（335 MB 要数小时），改为**分块并发**
  （1 MiB/块，10~24 连接）后稳定在 0.5~1.4 MB/s；
* 第一版并发下载器用 `HEAD` 探测大小，GitHub 的 release 资源对 HEAD 请求反复
  TLS 重置 → 改成 `Range: bytes=0-0` 读 `Content-Range`；
* 第二版对每段固定重试 12 次，遇长时间不前进的段会**放弃并留下空洞**，
  SHA-256 校验才发现（最终用官方 digest 比对通过）；
* QEMU 的 NSIS 安装包需要管理员权限，沙箱里弹不出 UAC → 用 7-Zip 的 NSIS
  解包功能直接把安装包解开（`7z x qemu-setup.exe`），无需安装。
