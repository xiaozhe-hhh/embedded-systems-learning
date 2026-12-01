# i.MX6ULL 车载座舱终端 · KEY0 输入驱动

目标是让板载按键 KEY0 触发一次可见的 Qt 界面动作。练习从设备树开始，逐步写到驱动和用户态。2026-12-01 的源码已能注册 GPIO 双边沿中断，在线程里采样并写内核日志。

| 阅读顺序 | 在代码里找什么 |
|---|---|
| [练习设备树](练习源码/dts/key0-practice.dtsi) | `study,alpha-key` 用于匹配。GPIO1_IO18 低有效，`linux,code` 约定此键表示回车。 |
| [板级入口](练习源码/dts/key0-lesson.dts) | 包含参考板级 DTS 和练习片段，再通过旧按键标签覆写节点状态。 |
| [自己写的驱动](练习源码/driver/alpha_key.c) | 先读 `alpha_key_probe()`，找到 GPIO 的申请、中断号的映射及线程的注册。再读 `alpha_key_irq_thread()`，看中断发生后如何采样。 |
| [模块 Makefile](练习源码/driver/Makefile) | `obj-m` 指定要生成的外部模块。 |

## 跟一遍回调的参数

`alpha_key_probe()` 用 `devm_kzalloc()` 为当前按键分配一份 `struct alpha_key`，把键码放入 `key->code`，把 GPIO 描述符放入 `key->gpio`。第 57–59 行注册中断时，第四个参数指定线程函数 `alpha_key_irq_thread`，最后一个参数传入同一个 `key`。

边沿中断唤醒线程后，第 18 行的 `struct alpha_key *key = data;` 取回该指针，第 19 行从 `key->gpio` 读取逻辑状态。键码 28 来自设备树，在按下和松开时都相同。日志中的 `pressed` 才是线程当次的采样结果。参照[项目代码流程图](../../每日记录/配图/2026-12-01/设备树与驱动/06-从设备树到KEY0中断回调.png)沿箭头复述。

## 怎样编译

模块需要已配置的教程内核源码与构建产物、ARM 交叉工具链。打开 Ubuntu Bash，在本目录下执行下面的命令。内核路径按实际安装位置调整。

```bash
kernel="$HOME/alpha/alientek-zzk/kernel-zzk/linux-imx-rel_imx_4.1.15_2.1.0_ga_alientek"
build_dir=$(mktemp -d /tmp/key0-build-XXXXXX)
cp 练习源码/driver/alpha_key.c 练习源码/driver/Makefile "$build_dir/" &&
make -C "$kernel" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- M="$build_dir" modules &&
file "$build_dir/alpha_key.ko" && modinfo -F vermagic "$build_dir/alpha_key.ko"
```

归档时验证了 Ubuntu 原文件与这四份练习文件的 SHA-256 一致。第 05 课驱动在虚拟机临时目录构建得到 ELF 32-bit ARM EABI5 模块，版本标记以 `4.1.15` 开头。板端此前实测的内核 release 是 `4.1.15-g3dc0a4b`。运行验证还需要配套的内核构建产物、练习 DTB 以及真实的按键日志。

板级参考文件位于[练习源码/dts/reference](练习源码/dts/reference/imx6ull-14x14-evk.dts)，保留原作者的 GPLv2 声明。编 DTB 时还需教程内核中的 SoC 设备树、引脚定义和 dt-bindings 头文件，预处理、dtc 编译和读回步骤见[第 02 课](02-编译并读回KEY0设备树.md)。

## 两处值得回看的细节

- `alpha_key_irq_thread()` 的日志还写着 `at probe`。这条消息实际在线程回调中输出，上板时应按回调位置解读。下次改代码可把文字改成 `in IRQ thread`。
- 设备树入口快照用 `status = "disable"` 标记旧按键。约定写法为 `"disabled"`，见第 02 课。在下一次编译 DTB 前统一拼写，再读回旧节点与新节点的状态。

## 项目路线

[00 环境](00-Ubuntu虚拟机与编译环境准备.md) → [01 写设备树](01-KEY0输入驱动-设备树入门.md) → [02 编译设备树](02-编译并读回KEY0设备树.md) → [03 匹配及 probe](03-编写KEY0平台驱动与probe.md) → [04 GPIO 采样](04-在probe中读取KEY0的GPIO.md) → [05 GPIO 中断](05-用GPIO双边沿中断观察KEY0.md)。

12 月 2 日先复习中断号映射、默认主处理函数和线程唤醒。之后把采样结果送进 input 子系统，用 evdev 的 C 程序读取按下和松开，再让 Qt 界面响应。上述用户态链路与板端效果均待实现或验证。[项目计划](../../学习计划/车载座舱终端项目驱动学习计划.md)
