# 1. 启动过程（从复位到 `main()`）

本工程的启动代码全部手写，没有 CMSIS、没有厂商 SDK/HAL、没有 IDE 生成的
`startup_*.s`、没有 RTOS，也没有半主机（semihosting）。

## 1.1 上电那一刻内存里有什么

QEMU 用 `-kernel build/firmware.elf` 把 ELF 中所有 `PT_LOAD` 段写到各自的
物理地址（`p_paddr`）上，然后让 CPU 从 ELF 的入口点开始执行。板级内存映射：

| 地址 | 内容 | 大小 |
|---|---|---|
| `0x00000000` | ZBT SSRAM1，代码区（可写，不是闪存） | 4 MiB |
| `0x00400000` | SSRAM1 的镜像 | 4 MiB |
| `0x20000000` | ZBT SSRAM2/3，数据区 | 4 MiB |
| `0x40004000` | CMSDK APB UART0（控制台） | — |
| `0x4002F000` | MPS2 串行配置控制器 SCC | — |
| `0xE000E000` | 私有外设总线（NVIC / SysTick / SCB） | 4 KiB |

因此镜像就是"就地执行"的：`.text` 的 VMA 与 LMA 都是 `0x0`，不需要搬移；
只有 `.data` 需要从代码区搬到 RAM。

## 1.2 异常向量表 `src/startup.s`

向量表放在 `.isr_vector` 段，由链接脚本强制排在整个镜像的最前面：

```
g_vectors:
    .word _estack            ; 0x00 初始 MSP = RAM 顶端
    .word Reset_Handler      ; 0x04 复位
    .word NMI_Handler        ; 0x08
    .word HardFault_Handler  ; 0x0C
    .word MemManage_Handler  ; 0x10
    .word BusFault_Handler   ; 0x14
    .word UsageFault_Handler ; 0x18
    .word 0 0 0 0            ; 0x1C..0x28 保留
    .word SVC_Handler        ; 0x2C
    .word DebugMon_Handler   ; 0x30
    .word 0                  ; 0x34 保留
    .word PendSV_Handler     ; 0x38
    .word SysTick_Handler    ; 0x3C
    .rept 32                 ; 外部中断 IRQ0..IRQ31
    .word Default_Handler
    .endr
```

Cortex-M3 复位时硬件自动做两件事，这也是向量表必须在前 8 字节的原因：

1. `MSP = vector[0]`（栈向低地址生长，所以填 RAM 顶端）；
2. `PC  = vector[1]`，并且把 xPSR.T 置 1（进入 Thumb 状态）。

表中每一项都是**奇数地址-1 的 Thumb 函数指针**，链接器会为 `%function`
符号设置 bit0，硬件据此识别 Thumb 代码；写成偶数会立刻触发 INVSTATE。

## 1.3 复位处理 `Reset_Handler`

```asm
ldr r0, =_estack        ; 1. 重新确认 SP（硬件已设置，这里防御性再设一次）
mov sp, r0
ldr r0, =_sidata        ; 2. 把 .data 从代码区搬到 RAM
ldr r1, =_sdata
ldr r2, =_edata
copy_data: cmp r1, r2 / bhs done / ldr r3,[r0],#4 / str r3,[r1],#4 / b copy_data
...
                        ; 3. .bss 清零
                        ; 4. bl SystemInit -> 只做板级初始化（UART）
                        ; 5. bl main
                        ; 6. main 若返回则进 fatal_halt() 死循环
```

第 2、3 步的符号全部来自链接脚本：`_sidata` 是 `.data` 的 LMA，
`_sdata/_edata` 是 VMA，`_sbss/_ebss` 是 `.bss` 的起止。C 语言标准要求所有
未显式初始化的静态存储为 0，而 RAM 上电内容未定义，所以必须自己清零。

## 1.4 链接脚本 `linker/mps2_an385.ld`

* `ENTRY(Reset_Handler)`：告诉链接器入口点，ELF 的 `e_entry` 就是它。
* `.isr_vector` 用 `KEEP()` 放置，防止 `--gc-sections` 把它当垃圾回收掉。
* `.data : { ... } > RAM AT> CODE`：VMA 在 RAM、LMA 在代码区，这是 `.data`
  需要搬运的根本原因；`_sidata = LOADADDR(.data)` 给出搬运源地址。
* `.bss (NOLOAD)`：不占镜像空间，只在 RAM 里预留。
* 两个 `ASSERT()`：栈空间不足 8 KiB，或 `.data` 的 LMA 未按 4 字节对齐时，
  链接直接失败，而不是给出一个会在运行时崩掉的镜像。

## 1.5 为什么没有半主机

半主机是 `BKPT 0xAB` + 调试器介入的机制。本工程：

* 用 `-nostdlib -nostartfiles` 链接，完全不引入 newlib（其 `_write` 就是
  走半主机）；
* 自己实现 `printf`（`src/console.c`），输出直接写 UART 寄存器；
* `make run` 与 `tools/run.ps1` 都显式传 `-semihosting-config enable=off`，
  这样即使有人不小心引入半主机调用，QEMU 也会立刻报错而不是悄悄工作。

可以自行验证镜像里没有 `BKPT`：

```bash
arm-none-eabi-objdump -d build/firmware.elf | grep -i bkpt   # 应当没有输出
```
