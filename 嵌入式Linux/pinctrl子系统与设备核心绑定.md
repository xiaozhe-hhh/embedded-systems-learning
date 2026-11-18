# pinctrl 子系统与设备核心绑定

## 学习记录

2026-11-12，学习讯为电子 Linux 驱动第十一期 pinctrl 子系统。本次课程围绕“设备在何时设置引脚复用”展开：先从 provider 驱动的 `probe()`、`pinctrl_desc`、`pinctrl_dev` 和操作集入手；再从 consumer 使用过程，学习 `dev_pin_info`、`pinctrl_bind_pins()` 和 settings 的建立。课程仍在学习中。

本文按工作区 Linux v6.17.7 记录源码路径。中文译文见[pin-control.rst 节选译文](../Linux文档/pinctrl中文译文/pin-control.rst)和[通用设备树 binding 译文](../Linux文档/pinctrl中文译文/pinctrl-bindings.txt)。

## 先回答：什么时候设置引脚复用？

要区分两个时间点：

1. **pinctrl provider 驱动 probe**：注册控制器、pin 列表、group/function、pinconf 操作和硬件访问能力。它使系统具备处理 pinctrl 状态的能力，但不等于替每个 consumer 选择了状态。
2. **consumer 设备绑定驱动**：device core 在调用 consumer 驱动 `probe()` 前运行 `pinctrl_bind_pins()`。它依据 consumer DTS 中的 `pinctrl-0` / `pinctrl-names` 找到状态并选择初始状态。通常选择 `default`；若有 `init` 状态则先选 `init`，probe 成功后在 `pinctrl_init_done()` 中视条件切换到 `default`。

因此，通常的 pinmux 已在 consumer 驱动 `probe()` 入口前完成。若驱动需要运行时切换 `sleep`、`idle` 或自定义状态，再显式调用 `pinctrl_select_state()`。

## 阶段一：provider 驱动注册

### 三个核心对象

- **`struct pinctrl_desc`**（`include/linux/pinctrl/pinctrl.h`）：provider 的描述符，登记控制器名称、可控制 pin 描述表及 `pctlops`、`pmxops`、`confops` 操作集。
- **`struct pinctrl_dev`**（`drivers/pinctrl/core.h`）：pinctrl core 为已注册控制器维护的运行时对象。它关联 desc、设备、驱动私有数据、pin/group/function 索引、GPIO ranges 和 controller hog 等状态。
- **操作集**：
  - `pinctrl_ops`：查询 pin group，并可将 DT 配置节点转换为 map。
  - `pinmux_ops`：枚举 mux function，查询 function 可用 groups，并通过 `set_mux()` 应用复用。
  - `pinconf_ops`：读取/设置单 pin 或 group 的电气配置。

可把关系理解为：驱动填写 `pinctrl_desc`，调用注册接口后得到 core 管理的 `pinctrl_dev`；操作集中的回调把通用 core 请求落到 SoC 寄存器实现。

### 三组操作集回调的职责

对应声明位于 `include/linux/pinctrl/pinctrl.h`、`pinmux.h` 和 `pinconf.h`。下面按 Linux v6.17.7 的接口理解；具体驱动可只实现适用的回调。

#### `struct pinctrl_ops`：pin 与 group 的组织、DT 映射

| 回调 | 职责 |
|---|---|
| `get_groups_count(pctldev)` | 返回控制器支持的 pin group 数量。 |
| `get_group_name(pctldev, selector)` | 按 selector 返回 group 名称。 |
| `get_group_pins(pctldev, selector, &pins, &num_pins)` | 返回指定 group 包含的 pin 编号数组及数量。 |
| `pin_dbg_show(pctldev, s, offset)` | 向 seq_file 输出指定 pin 的调试信息。 |
| `dt_node_to_map(pctldev, np_config, &map, &num_maps)` | 将控制器特定格式的设备树配置节点解析为通用 `pinctrl_map` 项。 |
| `dt_free_map(pctldev, map, num_maps)` | 释放 `dt_node_to_map()` 分配的 map 及其相关内存；不是把 map 反向转换成设备树节点。 |

#### `struct pinmux_ops`：功能复用与 GPIO/pinmux 协调

| 回调/字段 | 职责 |
|---|---|
| `request(pctldev, offset)` / `free(pctldev, offset)` | 通知 provider 有 pin 被申请/释放；`request` 可检查该 pin 是否可用于请求的功能。资源占用管理主要由 pinctrl core 处理。 |
| `get_functions_count()`、`get_function_name()` | 枚举控制器可提供的 mux function。 |
| `get_function_groups(..., &groups, &num_groups)` | 返回某个 function 可应用的 group 名称列表。 |
| `set_mux(pctldev, func_selector, group_selector)` | 将指定 group 切换到指定 function；provider 在此类回调中执行芯片相关的复用寄存器配置。 |
| `gpio_request_enable()` / `gpio_disable_free()` | 在 GPIO 子系统申请/释放管脚时，通知 pinctrl provider 将 pin 切到 GPIO 用途或释放相关控制。 |
| `gpio_set_direction(..., input)` | 从 pinctrl 路径设置 GPIO 复用管脚的输入/输出方向（若驱动支持）。 |
| `strict` | 为真时，不允许同一 pin 同时被 GPIO 和其他 mux 功能占用。 |

`request()` 的注释不宜理解成“它自己决定所有权”：core 管理 pin 的请求关系，provider 回调主要提供硬件/芯片特定的检查或准备操作。

#### `struct pinconf_ops`：电气属性配置

| 回调/字段 | 职责 |
|---|---|
| `is_generic`（启用 `CONFIG_GENERIC_PINCONF` 时） | 声明驱动是否使用通用 pinconf 参数。 |
| `pin_config_get()` / `pin_config_set()` | 查询/设置单个 pin 的配置；设置接口接收配置数组及数量。 |
| `pin_config_group_get()` / `pin_config_group_set()` | 查询/设置整个 group 的配置。 |
| `pin_config_dbg_show()` | 输出单 pin 的 pinconf 调试信息。 |
| `pin_config_group_dbg_show()` | 输出 group 的 pinconf 调试信息。 |
| `pin_config_config_dbg_show()` | 将单个编码后的 config 参数格式化为调试信息。 |

常见 pinconf 内容包括 bias/pull-up/pull-down、驱动强度、输入使能和低功耗状态等，具体支持项由芯片和驱动决定。注意 pinmux 选择“管脚连接到哪个功能”，pinconf 配置“管脚的电气特性”；两者可由同一 DTS 状态组合表达，但职责不同。

### Rockchip 数据结构如何接上通用 core

`drivers/pinctrl/pinctrl-rockchip.c` 中的 `struct rockchip_pinctrl` 是 Rockchip provider 的私有上下文，保存 regmap、设备、SoC 控制器数据、解析后的 groups/functions，以及嵌入其中的 `struct pinctrl_desc pctl` 和注册后得到的 `struct pinctrl_dev *pctl_dev`。

在 `rockchip_pinctrl_register()` 中，驱动把 `rockchip_pctrl_ops`、`rockchip_pmx_ops`、`rockchip_pinconf_ops` 分别赋给 `pctl.pctlops`、`pctl.pmxops`、`pctl.confops`，并填好 pin 描述数组 `pins` 与 `npins`。注册时将这个 desc 和 `info` 私有数据交给 core，core 创建并返回 `pinctrl_dev`。因此，`pinctrl_desc` 是驱动提供的静态能力描述，`pinctrl_dev` 是 core 持有的注册实例；`info->pctl_dev` 保存二者关联后的句柄。

`rockchip_pinctrl_parse_dt()` 先统计并分配 `info->functions`、`info->groups`，再遍历设备树子节点调用 `rockchip_pinctrl_parse_functions()`：function 名来自 function 节点名，`ngroups` 来自其子节点数，groups 名来自子节点名；随后 `rockchip_pinctrl_parse_groups()` 解析 `rockchip,pins` 中的 bank、pin、mux function 和 pinconf 配置。这里的数量和名字是驱动从 SoC/设备树描述解析后保存的运行时数据，之后由 `get_*` 回调提供给 pinctrl core，并非 `pinctrl_desc` 自身保存 function/group 数组。

```text
设备树 function/group 节点
  -> rockchip_pinctrl_parse_functions()
     -> rockchip_pinctrl_parse_groups()
        -> 填充 info->functions / info->groups / pin 与配置数据
  -> rockchip_pinctrl_register()
     -> pctl.pctlops / pmxops / confops 指向 Rockchip 回调集
     -> pinctrl core 注册，得到 pctl_dev
```

### RK3568/Rockchip probe 阅读顺序

源码：[`pinctrl-rockchip.c`](../linux-6.17.7/drivers/pinctrl/pinctrl-rockchip.c)

1. `rockchip_pinctrl_probe()` 检查设备树节点，分配 `struct rockchip_pinctrl`，依据 compatible 获取 SoC 专属 `rockchip_pin_ctrl` 数据，并映射 GRF/PMU 等寄存器资源。
2. probe 调用 `rockchip_pinctrl_register()`。
3. register 函数将 `rockchip_pctrl_ops`、`rockchip_pmx_ops`、`rockchip_pinconf_ops` 放入 `pinctrl_desc`，生成 pin 描述表。
4. `rockchip_pinctrl_parse_dt()` 解析 SoC pinctrl 节点中的 function/group；`rockchip_pinctrl_parse_groups()` 解析 Rockchip binding 专有的 `rockchip,pins`。
5. 调用 `devm_pinctrl_register()` 向 pinctrl core 注册控制器，得到 `info->pctl_dev`。
6. probe 保存 driver data，再 populate GPIO bank 子设备。

Rockchip 的注册片段：

```c
ctrldesc->pctlops = &rockchip_pctrl_ops;
ctrldesc->pmxops = &rockchip_pmx_ops;
ctrldesc->confops = &rockchip_pinconf_ops;
ctrldesc->pins = pindesc;
ctrldesc->npins = info->ctrl->nr_pins;

ret = rockchip_pinctrl_parse_dt(pdev, info);
if (ret)
    return ret;

info->pctl_dev = devm_pinctrl_register(dev, ctrldesc, info);
```

v6.17.7 的 pinctrl 头文件建议新驱动优先采用 `devm_pinctrl_register_and_init()`，但上游 Rockchip 驱动仍在使用兼容 API `devm_pinctrl_register()`；源码分析以当前代码实际行为为准。

`devm_pinctrl_register()` 是资源托管包装：先申请 devres 记录，再调用 `pinctrl_register()` 完成注册，成功后把返回的 `pinctrl_dev` 记入设备资源列表；设备解绑时 devres 回调自动注销控制器。注册失败则释放刚申请的 devres 并返回错误指针。因此调用者要检查 `IS_ERR()`，不能把错误指针当有效 `pinctrl_dev` 使用。

## 阶段二：consumer 状态建立与选择

### DTS 状态如何变成内部 map

客户端节点通常这样引用状态：

```dts
uart2 {
    pinctrl-names = "default", "sleep";
    pinctrl-0 = <&uart2m0_xfer>;
    pinctrl-1 = <&uart2_sleep>;
};
```

调用 `devm_pinctrl_get(dev)` 后，主要路径为：

```text
devm_pinctrl_get()
  -> pinctrl_get()
     -> create_pinctrl()
        -> pinctrl_dt_to_map()
           -> 逐个读取 pinctrl-N 和 pinctrl-names
           -> dt_to_map_one_config()
              -> 找到对应 pin controller
              -> 调用 provider 的 dt_node_to_map()
        -> 遍历属于该 consumer 的 pinctrl_map
           -> add_setting()
```

`pinctrl_dt_to_map()` 在 `drivers/pinctrl/devicetree.c`；它将设备树中的 phandle 状态解析成通用 map，并通过 provider 的 `pinctrl_ops.dt_node_to_map()` 取得控制器专有配置。之后 `create_pinctrl()` 过滤属于当前设备的 map，再为每条 map 调用 `add_setting()`。

### DT map、全局 map 链表与 consumer state 链表

把这条路径拆成“从 DT 生成映射”和“为 consumer 建状态”两段，更容易读清链表归属：

```text
device->pins
  -> dev_pin_info.p
     -> struct pinctrl（每个 consumer 的 handle）
        ├─ states: 该 consumer 的状态链表
        │    └─ pinctrl_state(name, settings 链表)
        │          └─ pinctrl_setting（mux/config 等单项设置）
        └─ dt_maps: 此 handle 从 DT 动态解析出的 map 块

全局 pinctrl_maps 链表
  └─ pinctrl_maps（map 数组块）
       └─ pinctrl_map 条目
```

具体过程如下：

1. `pinctrl_bind_pins()` 为 device core 的 consumer 取得 `dev_pin_info`，其 `p` 指向 `devm_pinctrl_get()` 返回的 `struct pinctrl` handle。每个 consumer 有自己的 handle、states 和 `dt_maps`。
2. `create_pinctrl()` 初始化 `p->states`、`p->dt_maps`，然后调用 `pinctrl_dt_to_map()`。后者按序读取 consumer 的 `pinctrl-0`、`pinctrl-1` 等属性和 `pinctrl-names`，对每个 phandle 找到配置节点。
3. `dt_to_map_one_config()` 沿配置节点父级查找对应 provider `pinctrl_dev`，调用 provider 的 `dt_node_to_map()` 生成 map。`dt_remember_or_free_map()` 给 map 条目补上 consumer 设备名、状态名和 controller 设备名，分配 `struct pinctrl_dt_map`，并将其挂到当前 `pinctrl` 的 `dt_maps` 链表；然后调用 **`pinctrl_register_mappings()`**。
4. `pinctrl_register_mappings()`（注意是复数 `mappings`）校验 map 条目后，将一个 `struct pinctrl_maps` map 数组块挂到全局 `pinctrl_maps` 链表。这个全局链表供后续查找；consumer 的 `dt_maps` 则负责追踪其 DT 动态 map 的所有权和释放。
5. `create_pinctrl()` 用 `for_each_pin_map`（定义在 `drivers/pinctrl/core.h`，课程里说的 `for_each_maps` 应是对它的简称）遍历全局映射，按 `dev_name` 过滤当前 consumer；若匹配，则 `add_setting()` 找到或创建同名 `pinctrl_state`，把每条 map 转成 `pinctrl_setting` 并挂到该 state 的 `settings` 链表。
6. `pinctrl_state` 保存的是一个具名状态及其 setting 列表，例如 `default`、`sleep`；`pinctrl->state` 记录当前选中的 state。settings 是待提交的配置描述，选择状态时才由 pinctrl core 调用 provider 操作集应用到硬件。

`dt_remember_or_free_map()` 名字体现了所有权分支：成功时记住动态 map，以便 consumer handle 释放时注销映射、调用 provider 的 `dt_free_map()` 并回收内存；准备失败时则立即释放 map。不要把全局 `pinctrl_maps` 链表、每个 consumer 的 `p->dt_maps` 链表和状态自己的 `settings` 链表当成同一条链表。

### 注意源码函数名：`add_setting()`

Linux v6.17.7 里函数实际名称是 **`add_setting()`（单数）**，定义于 `drivers/pinctrl/core.c`。它按 map 的状态名查找或创建 `pinctrl_state`，把 mux/config map 转成内部 `pinctrl_setting`，然后挂进该 state 的 settings 链表。

`add_setting()` 是**准备内部状态数据**，不直接切换引脚或写硬件寄存器。真正应用状态发生在 `pinctrl_select_state()` 的提交路径，由 core 调用 provider 的 mux/config 操作集。

### `dev_pin_info` 和自动绑定

`struct dev_pin_info` 定义在 `include/linux/pinctrl/devinfo.h`，device core 用 `dev->pins` 保存 consumer 的 pinctrl 信息：

| 成员 | 用途 |
|---|---|
| `p` | 设备的 `struct pinctrl` handle |
| `default_state` | 默认工作状态 |
| `init_state` | probe 阶段可选的初始状态 |
| `sleep_state` | 电源管理使用的可选睡眠状态 |
| `idle_state` | 可选的 runtime idle 状态 |

`pinctrl_bind_pins()` 在 `drivers/base/pinctrl.c`，由 `drivers/base/dd.c:really_probe()` 在 driver probe 前调用：

1. 为 `dev->pins` 分配 `dev_pin_info`。
2. `devm_pinctrl_get()` 获取消费端 handle，并由其路径解析设备树状态和创建 settings。
3. 查找 `default`。没有 `default` 状态时允许设备继续，不强制要求所有设备都配置 pinctrl。
4. 如果有 `init`，先选择 `init`；没有时选择 `default`。
5. 有 `CONFIG_PM` 时查找可选 `sleep`、`idle` 状态。

如果 consumer 在 probe 成功前仍保持 `init`，device core 随后调用 `pinctrl_init_done()`，它会切到 `default`。如果 provider 尚未就绪，相关路径可返回 `-EPROBE_DEFER`，consumer 之后会重试。

这解释了课程提出的问题：**引脚复用并非由 LED/UART 等 consumer 每次访问 GPIO 时临时设置；常规初始状态由 device core 在 consumer probe 前自动应用。**

## DTS 示例：客户端和 provider

Linux v6.17.7 的 [`rk3568-radxa-cm3i.dtsi`](../linux-6.17.7/arch/arm64/boot/dts/rockchip/rk3568-radxa-cm3i.dtsi) 包含如下 LED 状态：

```dts
gpio-leds {
    compatible = "gpio-leds";
    led-0 {
        gpios = <&gpio0 RK_PA6 GPIO_ACTIVE_HIGH>;
        pinctrl-names = "default";
        pinctrl-0 = <&led_user_en>;
    };
};

&pinctrl {
    leds {
        led_user_en: led_user_en {
            rockchip,pins = <0 RK_PA6 RK_FUNC_GPIO &pcfg_pull_none>;
        };
    };
};
```

第一段是使用引脚的 consumer，声明默认状态指向 `led_user_en`；第二段在 Rockchip pinctrl provider 下定义具体 pinmux 和 pinconf。这个例子来自 Radxa CM3I 设备树，仅用于源码阅读，不代表用户自己的开发板配置。

## 源码阅读顺序

1. 先读 `Documentation/driver-api/pin-control.rst` 中 provider、group、pinconf、consumer request 和 runtime pinmuxing 章节。
2. 读 `Documentation/devicetree/bindings/pinctrl/pinctrl-bindings.txt`，理解 `pinctrl-names`/`pinctrl-N`。
3. 查 `include/linux/pinctrl/pinctrl.h`、`pinmux.h`、`pinconf.h` 中描述符和回调接口。
4. 跟 `pinctrl-rockchip.c` 的 `rockchip_pinctrl_probe()` → `rockchip_pinctrl_register()`。
5. 跟 `drivers/base/dd.c` → `pinctrl_bind_pins()` → `devm_pinctrl_get()` → `pinctrl_dt_to_map()` → `add_setting()`。
6. 最后追 `pinctrl_select_state()`，观察 settings 怎样到达 `set_mux()` 和 pinconf 回调。

## 复盘问题

- `pinctrl_desc` 与 `pinctrl_dev` 各由谁填写/管理？
- provider 注册时和 consumer 绑定时各做什么？
- `pinctrl_bind_pins()` 在 consumer `probe()` 的前后分别发生什么？
- `init` 与 `default` 两个状态怎样衔接？
- `add_setting()` 为什么不等于“设置寄存器”？
- `gpiod_set_value*()` 和 pinctrl 的职责如何区分？
- `pinctrl_ops`、`pinmux_ops`、`pinconf_ops` 各负责哪一层？
- Rockchip 解析出的 function/group 数据怎样通过 `pinctrl_desc` 的回调交给 pinctrl core？
