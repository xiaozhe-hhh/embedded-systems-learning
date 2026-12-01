# 第四课　在 probe 里读取 KEY0 的 GPIO

第三课里，`linux,code = <KEY_ENTER>` 让你知道“这个按键代表回车”。这次解决另一个问题：驱动怎样知道“按键此刻是否按下”？本课在 `probe()` 中采样一次。用户在 Ubuntu 的 VS Code 编辑自己的源码，文末提供完整对照版本。

## 1. 从自己写的设备树开始

打开 Ubuntu 工程 `~/project/vehicle-terminal-key(my)/dts/key0-practice.dtsi` 第 15 行。

```dts
key-gpios = <&gpio1 18 GPIO_ACTIVE_LOW>;
```

这里有两个名字供不同层使用。驱动拿功能名 `"key"` 去申请资源，GPIO 框架据此在当前设备节点查找 `key-gpios`。右边告诉框架该资源位于 GPIO1 控制器的第 18 号线，并约定物理低电平表示按下。

| 对象 | 在你的驱动里代表什么 |
|---|---|
| `struct device *dev` | `&pdev->dev` 的简写，指向当前平台设备内嵌的通用设备对象。框架靠它找设备树节点，并记录申请到的资源。 |
| `struct gpio_desc *key_gpio` | 指向 GPIO 框架管理的那条线的描述对象。驱动用它读取按键。局部指针离开函数后，申请成功的 GPIO 仍由当前设备持有，解绑或探测失败时由 devres 释放。 |
| `u32 code` 和 `int pressed` | 前者保存设备树给定的键码，后者保存这次采样的逻辑状态。按键按下或松开会改变后者。 |

## 2. 在原来的 probe 里加两个动作

在 Ubuntu 打开 `driver/alpha_key.c`。先保留第三课读取 `linux,code` 的代码，在它成功之后加入以下操作。补入的头文件、变量声明、错误分支见下一节完整源码。

1. **申请输入线。** `devm_gpiod_get(dev, "key", GPIOD_IN)` 取得该设备名为 `key` 的 GPIO，并将方向设为输入。`devm_` 表示由设备资源机制负责回收。成功时返回描述符指针，失败时返回编码了错误号的指针。`IS_ERR` 判断是否失败，`PTR_ERR` 取出负错误号，交给 `probe()` 的调用者。如果返回 `-EPROBE_DEFER`，说明依赖暂未就绪，保留原错误号可让驱动核心安排重试。
2. **读取逻辑状态。** `gpiod_get_value_cansleep(key_gpio)` 在允许睡眠的上下文中读一次。这里的 `probe()` 符合条件。对本项目的低有效输入，板上开关松开时，上拉使物理电平为高，返回逻辑 0；按下时按键接地，返回逻辑 1。直接打印返回值即可。

```mermaid
flowchart LR
    A["probe 取得当前设备"] --> B["用 key 查 key-gpios"]
    B --> C["申请 GPIO1_IO18 并配置为输入"]
    C --> D["读取物理电平"]
    D --> E["按低有效约定转换"]
    E --> F["打印 pressed"]
```

这个时间点决定了日志的含义。假设在绑定时松着按键，`probe()` 打印一次 `pressed=0` 就返回。两秒钟后按下属于另一次电平变化，下一课会用 GPIO 中断捕捉它，并在后续通过 input/evdev 送给应用。

## 3. 完整对照源码

文件为 Ubuntu 工程下的 `driver/alpha_key.c`。匹配表和注册方式沿用第三课。你可以只手写头文件、局部变量和 `probe()` 内新增的部分。

```c
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/err.h>

static int alpha_key_probe(struct platform_device *pdev)
{
    struct device *dev = &pdev->dev;
    struct gpio_desc *key_gpio;
    u32 code;
    int pressed;
    int ret;

    ret = of_property_read_u32(dev->of_node, "linux,code", &code);
    if (ret) {
        dev_err(dev, "cannot read linux,code: %d\n", ret);
        return ret;
    }

    key_gpio = devm_gpiod_get(dev, "key", GPIOD_IN);
    if (IS_ERR(key_gpio)) {
        ret = PTR_ERR(key_gpio);
        if (ret != -EPROBE_DEFER)
            dev_err(dev, "cannot request key GPIO: %d\n", ret);
        return ret;
    }

    pressed = gpiod_get_value_cansleep(key_gpio);
    dev_info(dev, "KEY0 code=%u pressed=%d at probe\n", code, pressed);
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

将采样代码放在 GPIO 申请成功的分支后面。申请失败就返回，避免把错误指针传给读函数。这里的 `key_gpio` 足够完成一次采样；到中断处理也需要它时，再将它存入每个设备自己的驱动数据。

## 4. 在 VS Code 跳进教程内核

以下路径相对于 Ubuntu 的 `~/alpha/alientek-zzk/kernel-zzk/linux-imx-rel_imx_4.1.15_2.1.0_ga_alientek/`。在驱动里用 F12 跟进，或用 Ctrl+P 打开文件、Ctrl+G 到指定行。

| 源码位置 | 读哪件事 |
|---|---|
| `include/linux/gpio/consumer.h:448` | 这版内核用宏包装 `devm_gpiod_get`，F12 先落在宏上是正常的。 |
| `drivers/gpio/devres.c:99` | `__devm_gpiod_get_index` 为描述符申请资源记录，成功后把记录附到设备。 |
| `drivers/gpio/gpiolib.c:1663` | `of_find_gpio` 用功能名和后缀组成属性名，再从当前设备的节点读取 GPIO 和极性。 |
| `drivers/gpio/gpiolib.c:1549` | `gpiod_get_value_cansleep` 先读原始值，再检查 `FLAG_ACTIVE_LOW`，满足条件就执行 `value = !value`。这一步解释了为什么按下返回 1。 |

## 5. 本课验收

`driver/Makefile` 仍是第三课的一行 `obj-m := alpha_key.o`。按[第三课第 4 节](03-编写KEY0平台驱动与probe.md)重新将**刚保存的源码**和 Makefile 复制到新临时目录编译。用 `file "$build_dir/alpha_key.ko"` 确认生成了 ARM 模块。

助手已用本讲义代码、你现有的 Makefile 和 Ubuntu 教程内核在临时目录编译通过。模块版本标记以 `4.1.15` 开头，板端记录为 `4.1.15-g3dc0a4b`。待使用配套模块且板端加载练习设备树后，若按键松开时绑定成功，预期日志为 `KEY0 code=28 pressed=0 at probe`。此处是供上板时对照的预期值。

**复盘一问。** 电路在按下时产生低电平，应用将来应看到按下事件。读函数已经做了哪次转换？如果驱动再取一次反，会怎样？
