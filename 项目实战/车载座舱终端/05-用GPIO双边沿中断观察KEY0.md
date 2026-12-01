# 第 05 课　用 GPIO 双边沿中断观察 KEY0

第 04 课的 `probe()` 能回答“驱动绑定时，KEY0 有没有被按住”。假设启动时松着按键，过两秒才按下，谁会再来读这条 GPIO？这节课让 GPIO 控制器在电平变化时通知内核，由内核调度你的函数读一次按键。先用日志观察这条路径，下一阶段再把状态交给 input 子系统和用户程序。

## 1. 在纸上走一遍按下和松开

沿用 Ubuntu 工程 `dts/key0-practice.dtsi` 中的 `key-gpios = <&gpio1 18 GPIO_ACTIVE_LOW>;`。这里的 18 是控制器内的线号。驱动可以直接从这条 GPIO 查出 Linux 为它分配的 IRQ 号，本练习的节点只需已有的 GPIO 属性来定位这条线。

| 手的动作 | 引脚电平 | 控制器要检测的边沿 | 电平稳定时，驱动读出的逻辑值 |
|---|---|---|---|
| 按下 KEY0 | 高 → 低 | 下降沿 | 1 |
| 松开 KEY0 | 低 → 高 | 上升沿 | 0 |

`GPIO_ACTIVE_LOW` 约定怎样解释读到的电平；驱动在申请 IRQ 时用两个触发标志选择监听哪些物理变化。所以两处都要写。**IRQ 只通知“发生过变化”，按键状态取决于线程实际采样的时刻。**

```mermaid
flowchart LR
    A["probe 取得 GPIO 描述符"] --> B["映射 IRQ，注册处理函数"]
    B --> C["等待电平边沿"]
    C --> D["内核唤醒 IRQ 线程"]
    D --> E["回调读 GPIO，打印 pressed"]
    E --> C
```

## 2. 打开自己的驱动，分三步改

在 Ubuntu VS Code 打开 `~/project/vehicle-terminal-key(my)/driver/alpha_key.c`。先找到上节课的 `key_gpio`、`code` 和 `pressed`。前两个要留给以后运行的中断线程，`pressed` 只需在每次采样时临时保存。

1. **把要跨函数使用的数据放到一起。** 在 `probe()` 前定义 `struct alpha_key`，其中 `dev` 指向当前设备，用于打印带设备名的日志，`gpio` 指向 GPIO 描述符，`code` 保存键码。在 `probe()` 中用 `devm_kzalloc(dev, sizeof(*key), GFP_KERNEL)` 给这个设备分配一份清零的数据。返回空指针表示内存不足。设备解绑时框架会释放它。这样即使 `probe()` 已返回，回调收到的指针仍然有效。
2. **在 GPIO 申请成功之后映射并申请 IRQ。** `gpiod_to_irq(key->gpio)` 返回 Linux IRQ 号，负值表示映射失败，直接返回原错误。`devm_request_threaded_irq()` 才负责注册处理函数。传入当前设备、刚查到的 IRQ、主处理函数 `NULL`、你的线程函数、触发标志、显示名称及 `key`。主处理函数留空时内核提供默认处理函数来唤醒线程。`IRQF_ONESHOT` 让这条 IRQ 在线程处理期间保持屏蔽。注册返回 0 表示成功，负值沿 `probe()` 返回。先填好所有字段再注册，中断可能立即到来。
3. **在线程函数里读按键。** 内核调用 `alpha_key_irq_thread(int irq, void *data)` 时，把注册时传入的 `key` 作为 `data` 交还给你。转回 `struct alpha_key *`，即可用 `gpiod_get_value_cansleep(key->gpio)` 读取逻辑值。这个读取接口允许睡眠，放在线程上下文中合适。打印后返回 `IRQ_HANDLED`，告诉 IRQ 核心这次中断已处理。

本例按“每个设备的数据 → GPIO → IRQ”的顺序申请资源，解绑时框架逆序释放，先撤销 IRQ 并等待正在执行的处理函数结束，再释放它用到的 GPIO 和数据。无需用全局变量保存按键。

## 3. 完整对照源码

文件为 `driver/alpha_key.c`。保留你已有的匹配表、注册代码和一行 Makefile。上节课“绑定时采样”的日志在此改成“开始监听”的日志，每次边沿引起的采样另打一行。

```c
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/gpio/consumer.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/slab.h>

struct alpha_key {
    struct device *dev;
    struct gpio_desc *gpio;
    u32 code;
};

static irqreturn_t alpha_key_irq_thread(int irq, void *data)
{
    struct alpha_key *key = data;
    int pressed = gpiod_get_value_cansleep(key->gpio);

    dev_info(key->dev, "KEY0 irq=%d code=%u pressed=%d\n",
             irq, key->code, pressed);
    return IRQ_HANDLED;
}

static int alpha_key_probe(struct platform_device *pdev)
{
    struct device *dev = &pdev->dev;
    struct alpha_key *key;
    int irq;
    int ret;

    key = devm_kzalloc(dev, sizeof(*key), GFP_KERNEL);
    if (!key)
        return -ENOMEM;
    key->dev = dev;

    ret = of_property_read_u32(dev->of_node, "linux,code", &key->code);
    if (ret) {
        dev_err(dev, "cannot read linux,code: %d\n", ret);
        return ret;
    }

    key->gpio = devm_gpiod_get(dev, "key", GPIOD_IN);
    if (IS_ERR(key->gpio)) {
        ret = PTR_ERR(key->gpio);
        if (ret != -EPROBE_DEFER)
            dev_err(dev, "cannot request key GPIO: %d\n", ret);
        return ret;
    }

    irq = gpiod_to_irq(key->gpio);
    if (irq < 0) {
        dev_err(dev, "cannot map GPIO to IRQ: %d\n", irq);
        return irq;
    }

    ret = devm_request_threaded_irq(dev, irq, NULL, alpha_key_irq_thread,
                                    IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING |
                                    IRQF_ONESHOT, dev_name(dev), key);
    if (ret) {
        dev_err(dev, "cannot request IRQ %d: %d\n", irq, ret);
        return ret;
    }

    dev_info(dev, "KEY0 listening on irq=%d code=%u\n", irq, key->code);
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

## 4. 在 Ubuntu 编译和跳转

在 Ubuntu 终端运行以下命令。临时目录避免旧内核构建工具解析工程名中的括号。

```bash
proj="$HOME/project/vehicle-terminal-key(my)"
kernel="$HOME/alpha/alientek-zzk/kernel-zzk/linux-imx-rel_imx_4.1.15_2.1.0_ga_alientek"
build_dir=$(mktemp -d /tmp/alpha-key05-XXXXXX)
cp "$proj/driver/alpha_key.c" "$proj/driver/Makefile" "$build_dir/" &&
make -C "$kernel" ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- M="$build_dir" modules &&
file "$build_dir/alpha_key.ko" &&
modinfo -F vermagic "$build_dir/alpha_key.ko"
```

**本次验收**是用自己刚保存的源码编出 `alpha_key.ko`，看到 `ELF 32-bit` 和 `ARM`。助手已在教程虚拟机用这份对照源码独立编译通过，模块版本标记以 `4.1.15` 开头。板端报告的版本是 `4.1.15-g3dc0a4b`。板端加载、实际电平和按键日志留待使用配套内核构建产物部署后验证。

| 在上述教程内核中跳转到 | 阅读时抓住的问题 |
|---|---|
| `drivers/gpio/gpiolib.c:1467`，`gpiod_to_irq` | 内核如何把描述符转交给 GPIO 控制器映射 IRQ？ |
| `kernel/irq/devres.c:47`，`devm_request_threaded_irq` | 设备资源层怎样登记 IRQ 以便解绑时释放？ |
| `kernel/irq/manage.c:1496`，`request_threaded_irq`，以及同文件第 685 行 | 谁在主处理函数填 `NULL` 时提供默认回调，它返回什么来唤醒线程？ |
| `drivers/gpio/gpio-mxc.c:187`，`IRQ_TYPE_EDGE_BOTH` 分支 | i.MX GPIO 控制器如何处理双边沿的请求？ |

## 5. 将来上板时看什么

绑定成功后，预期先看到一条 `KEY0 listening on irq=… code=28`。在板端运行 `dmesg | grep KEY0` 可看驱动日志，`cat /proc/interrupts` 可对照中断次数。按下并保持、再松开，稳定时的预期值依次是 `pressed=1`、`pressed=0`。机械触点抖动可能触发多次，较快的变化也可能在屏蔽期间合并。`IRQF_ONESHOT` 只覆盖线程处理期间，无法保证每个动作只记一次；等有实测现象后再处理消抖。

这一版将状态写到内核日志。要让座舱应用收到 `EV_KEY / KEY_ENTER`，下一阶段会在同一处采样后向 input 核心上报，应用再通过 evdev 读取。

**回忆一下**　如果只申请下降沿，慢慢按下一次、松开一次，哪一个动作还会唤醒你的线程？
