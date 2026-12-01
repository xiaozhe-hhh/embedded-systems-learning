# 第三课　让驱动认出自己的 KEY0 节点

你在设备树里写了 `compatible = "study,alpha-key"` 和 `linux,code = <KEY_ENTER>`。今天写一个驱动，让 Linux 能把这个节点交给你的代码。先在 Ubuntu 完成编译。等板端具备这份设备树和匹配的模块时，一行内核日志就能检验绑定是否成功。

## 1. 对照原项目

项目运行说明（本地工作区参考）给出的顺序是编译板级 DTS、部署 DTB、编译模块、上板加载。它描述的安装布局是将 `/dev/mmcblk1p1` 挂载到 `/boot` 并替换原文件。用户板上该分区已经挂载，目录列表为空。本课沿用项目的板级参考源码，基于第二课的练习 DTB 继续写驱动；启动部署留到实际上板环节。

原项目的 gpio_key.c（本地工作区参考） 第 39 行按名字找 `mykey`，其字符设备接口是 `/dev/key`。我们前两课设计的节点名为 `key`，计划通过 input/evdev 接入应用。下文是为它新写的驱动。原项目的 Makefile 写有固定内核路径和另一个模块名，本练习使用自己的 Makefile。

## 2. 在 Ubuntu 的 VS Code 写两个文件

打开工程的 `driver/` 文件夹，新建 `alpha_key.c`，完整源码如下。

```c
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>

static int alpha_key_probe(struct platform_device *pdev)
{
    u32 code;
    int ret;

    ret = of_property_read_u32(pdev->dev.of_node, "linux,code", &code);
    if (ret) {
        dev_err(&pdev->dev, "cannot read linux,code: %d\n", ret);
        return ret;
    }
    dev_info(&pdev->dev, "KEY0 matched, code=%u\n", code);
    return 0;
}

static const struct of_device_id alpha_key_ids[] = {
    { .compatible = "study,alpha-key" },
    { }
};
MODULE_DEVICE_TABLE(of, alpha_key_ids);

static struct platform_driver alpha_key_driver = {
    .probe = alpha_key_probe,
    .driver = {
        .name = "alpha_key",
        .of_match_table = alpha_key_ids,
    },
};
module_platform_driver(alpha_key_driver);

MODULE_LICENSE("GPL");
```

在同一目录新建 `Makefile`，只需一行。Kbuild 会根据同名的 `alpha_key.c` 构建可加载模块 `alpha_key.ko`。

```makefile
obj-m := alpha_key.o
```

## 3. 沿着节点读到 probe

```mermaid
flowchart TD
    A["设备树节点 /key 对应的平台设备"] --> C["platform 总线匹配 compatible"]
    B["模块注册 alpha_key_driver"] --> C
    C -->|"匹配成功后尝试探测"| D["alpha_key_probe 接收 pdev"]
    D --> E["读 linux,code"]
    E -->|"成功"| F["打印键码并返回 0"]
    E -->|"失败"| G["记录错误并返回错误码"]
```

1. **注册驱动。** `alpha_key_driver` 是这个模块定义的 `struct platform_driver` 实例。`module_platform_driver` 生成模块加载时注册、卸载时注销的入口。`.driver.name` 给驱动命名，`.driver.of_match_table` 指向本驱动支持的设备树标识表 `alpha_key_ids`。表的最后一项 `{ }` 标记结束。`MODULE_DEVICE_TABLE` 导出匹配别名，供用户态模块工具使用。
2. **取得设备。** 平台总线比对设备节点和匹配表。设备与驱动匹配后，核心调用 `.probe` 指向的 `alpha_key_probe`，把当前设备指针 `pdev` 传进来。该对象由设备模型维护。`pdev->dev` 是其中通用的设备对象，`.of_node` 指向这一个设备的设备树节点。
3. **读取键码。** 局部变量 `code` 类型为 `u32`，容纳一个 32 位无符号整数。`of_property_read_u32` 从给定节点读取名为 `linux,code` 的属性，并通过 `&code` 写回数值。`ret` 保存读取结果，零表示成功，负数表示属性缺失、为空或数据长度不足等错误。失败分支通过 `dev_err` 带上设备信息写入日志，并将错误返回给核心。
4. **观察结果。** 成功分支的 `dev_info` 将键码写进内核日志，`return 0` 表示这次探测成功。按前一课的节点，预期日志含 `KEY0 matched, code=28`。这里只读取配置，按下按键的事件将在后续 GPIO/IRQ、input 注册完成后才会出现在 evdev 接口。

在 Ubuntu 的 VS Code 中打开工程文件夹 `~/project/vehicle-terminal-key(my)`。工程的 `.vscode/c_cpp_properties.json` 已配置 ARM GCC、教程内核头文件、`linux/kconfig.h` 和驱动源码索引。实测在 `alpha_key.c` 输入 `pdev->` 后，成员候选包含 `dev`、`id`、`name`、`num_resources`。可用 Ctrl+Space 手动调出补全。

**跟着代码走一遍。** 光标放在第 10 行的 `of_property_read_u32` 上按 F12，可到 `include/linux/of.h:857`。再对其中的 `of_property_read_u32_array` 按 F12，索引完成后可进入 `drivers/of/base.c:1255`。若出现多个候选，选 `drivers/of/base.c` 查看本课启用设备树支持时走的实现。Alt+左箭头返回上一处。

以下行号对应 Ubuntu 教程内核 `linux-imx-rel_imx_4.1.15_2.1.0_ga_alientek`，也可以用 Ctrl+G 直接定位。

| 内核树内的文件 | 行 | 看什么 |
|---|---:|---|
| `include/linux/platform_device.h` | 174 | `struct platform_driver` 中的回调和通用驱动成员 |
| `drivers/base/platform.c` | 830 | 平台总线调用 `of_driver_match_device` 做设备树匹配 |
| `include/linux/of.h` | 857 | `of_property_read_u32` 的三个参数 |

## 4. 编译，观察产物

在 Ubuntu 终端运行以下命令。源码由你在工程中编辑，临时目录放构建用副本和产物，避免把带括号的工程路径传给旧版 Kbuild。

```bash
cd "$HOME/project/vehicle-terminal-key(my)/driver"
kernel_dir="$HOME/alpha/alientek-zzk/kernel-zzk/linux-imx-rel_imx_4.1.15_2.1.0_ga_alientek"
build_dir=$(mktemp -d -t alpha-key-probe-XXXXXX)
cp alpha_key.c Makefile "$build_dir/" &&
    make -C "$kernel_dir" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- M="$build_dir" modules
```

`-C` 指向已准备好的内核构建树，`M` 指向此次外部模块的源码目录。`ARCH=arm` 选择 ARM 架构，`CROSS_COMPILE` 是编译工具名称的共同前缀。构建成功后运行：

```bash
file "$build_dir/alpha_key.ko"
modinfo -F vermagic "$build_dir/alpha_key.ko"
```

**本课验证范围。** 助手已在 Ubuntu 临时目录用上述源码与教程构建树生成 ARM 32 位模块。模块版本标记以 `4.1.15` 开头，板端实测 release 是 `4.1.15-g3dc0a4b`。这份产物用于学习编译。上板加载前另行核对与板端匹配的内核构建树、配置及符号版本。实际匹配、probe 日志和按键事件仍待板端验证。

复盘时，找出代码中决定“哪个驱动认领这个设备”和“认领后从哪个节点取键码”的两行，再指回你自己的 DTSI。
