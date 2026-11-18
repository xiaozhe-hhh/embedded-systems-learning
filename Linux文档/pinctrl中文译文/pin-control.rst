PINCTRL（引脚控制）子系统：课程相关节选译文
============================================

本文根据工作区 Linux v6.17.7 的
``Documentation/driver-api/pin-control.rst`` 选取课程相关章节翻译并补充
源码导航，**不是原文全文翻译**。代码标识符保留英文；具体硬件属性仍以 SoC
对应的设备树 binding 和驱动实现为准。

原文：
`pin-control.rst <../../linux-6.17.7/Documentation/driver-api/pin-control.rst>`_.

另见通用设备树客户端 binding 的完整译文：
`pinctrl-bindings.txt <pinctrl-bindings.txt>`_.

引脚控制子系统
--------------

Linux pinctrl 子系统主要处理：

* 枚举并命名可控制的引脚。
* 对引脚、焊盘等进行复用选择（pin multiplexing）。
* 配置引脚电气属性，例如偏置（上拉/下拉）、驱动方式、开漏和驱动强度。

**pinctrl 控制器**是能够控制一组引脚的硬件，通常由寄存器组成。编号空间
属于各自的控制器，可以不连续。控制器驱动向 pinctrl core 注册控制器描述符
及其引脚列表。

Provider 驱动注册
-----------------

课程中提到的 ``pinctrl_desc`` 是 provider 向 pinctrl core 提交的静态描述：
控制器名称、引脚表，以及通用 pin、pinmux、pinconf 操作集。操作集中的函数
指针由芯片驱动实现，core 在需要查询分组或真正切换硬件时调用它们。

下面是框架文档的简化示例：

.. code-block:: c

    static const struct pinctrl_pin_desc demo_pins[] = {
        PINCTRL_PIN(0, "A8"),
        PINCTRL_PIN(1, "B8"),
        /* 其余引脚 */
    };

    static struct pinctrl_desc demo_desc = {
        .name = "demo-pinctrl",
        .pins = demo_pins,
        .npins = ARRAY_SIZE(demo_pins),
        .pctlops = &demo_pinctrl_ops,
        .pmxops = &demo_pinmux_ops,
        .confops = &demo_pinconf_ops,
        .owner = THIS_MODULE,
    };

    /* 在控制器 probe 中完成初始化后注册 */
    ret = devm_pinctrl_register_and_init(dev, &demo_desc, driver_data,
                                         &pctldev);
    if (ret)
        return ret;
    return pinctrl_enable(pctldev);

主要操作集的职责：

* ``pinctrl_ops``：描述 pin group，例如查询 group 数量、名称和其中的 pin；
  设备树解析也可由 ``dt_node_to_map`` / ``dt_free_map`` 完成。
* ``pinmux_ops``：描述 function 与 group 的关系，并提供 ``set_mux`` 等回调
  来设置复用功能。
* ``pinconf_ops``：设置或读取单 pin/group 的电气配置。

``struct pinctrl_dev``（通常以 ``pctldev`` 命名）是注册后的控制器运行时对象，
由 core 管理，内部关联 ``pinctrl_desc``、设备、驱动私有数据、pin/group/function
索引、GPIO ranges 以及 hog 状态。它不同于驱动自己填写的 ``pinctrl_desc``。

### RK3568/Rockchip provider 实例

Linux v6.17.7 的 ``drivers/pinctrl/pinctrl-rockchip.c`` 中，
``rockchip_pinctrl_probe()`` 获取 SoC 匹配数据、建立寄存器映射，然后调用
``rockchip_pinctrl_register()``。后者填充描述符、生成 pin 描述、解析 Rockchip
设备树分组，最后注册 provider。简化摘录如下：

.. code-block:: c

    ctrldesc->name = "rockchip-pinctrl";
    ctrldesc->owner = THIS_MODULE;
    ctrldesc->pctlops = &rockchip_pctrl_ops;
    ctrldesc->pmxops = &rockchip_pmx_ops;
    ctrldesc->confops = &rockchip_pinconf_ops;

    ctrldesc->pins = pindesc;
    ctrldesc->npins = info->ctrl->nr_pins;

    ret = rockchip_pinctrl_parse_dt(pdev, info);
    if (ret)
        return ret;

    info->pctl_dev = devm_pinctrl_register(dev, ctrldesc, info);

此处为上游现存驱动的摘录；虽然 v6.17.7 头文件建议新代码优先使用
``devm_pinctrl_register_and_init()``，Rockchip 驱动仍使用兼容的
``devm_pinctrl_register()``。驱动阅读应以源码中的真实调用为准。

Consumer DTS 如何变成 state
---------------------------

客户端设备可以声明命名状态，并引用 pin controller 下的配置节点：

.. code-block:: dts

    uart2 {
        pinctrl-names = "default", "sleep";
        pinctrl-0 = <&uart2m0_xfer>;
        pinctrl-1 = <&uart2_sleep>;
    };

``pinctrl-names`` 给编号状态命名；``pinctrl-0``、``pinctrl-1`` 中的 phandle
指向 pin controller 节点下的配置子节点。具体配置节点格式由控制器 binding
定义。通用规则见 ``Documentation/devicetree/bindings/pinctrl/pinctrl-bindings.txt``。

以 RK3568 的 Rockchip binding 为例，设备节点选择状态，SoC pinctrl 节点提供
具体 pin 组：

.. code-block:: dts

    /* 客户端：来自 rk3568-radxa-cm3i.dtsi 的 LED 示例 */
    led-0 {
        gpios = <&gpio0 RK_PA6 GPIO_ACTIVE_HIGH>;
        pinctrl-names = "default";
        pinctrl-0 = <&led_user_en>;
    };

    /* provider 的 pin 配置节点 */
    &pinctrl {
        leds {
            led_user_en: led_user_en {
                rockchip,pins = <0 RK_PA6 RK_FUNC_GPIO &pcfg_pull_none>;
            };
        };
    };

``rockchip,pins`` 是 Rockchip 专有格式，不能套用到其他芯片。

设备核心何时设置复用
--------------------

上游 Linux v6.17.7 的 ``drivers/base/dd.c`` 在调用驱动 ``probe()`` 之前先调用
``pinctrl_bind_pins(dev)``。因此一般的 ``default`` pinctrl state 会在 consumer
驱动 ``probe()`` 开始前被选择，而不是等驱动自己第一次操作 GPIO 时才设置。

简化调用链：

.. code-block:: text

    driver core: really_probe()
      -> pinctrl_bind_pins(dev)                # probe 前
         -> devm_pinctrl_get(dev)
            -> pinctrl_get() / create_pinctrl()
               -> pinctrl_dt_to_map()          # 解析 pinctrl-N 和 pinctrl-names
                  -> dt_to_map_one_config()
                     -> provider 的 dt_node_to_map()
               -> add_setting()                # 构造命名 state 中的 setting
         -> lookup "default" 和可选的 "init"
         -> select "init"；没有 init 时 select "default"
      -> call_driver_probe()
      -> pinctrl_init_done(dev)                 # probe 成功后
         -> 若仍停留在 init，则切换到 default

``struct dev_pin_info`` 定义于 ``include/linux/pinctrl/devinfo.h``，由设备核心
通过 ``dev->pins`` 保存消费端 pinctrl handle 及各状态指针：

* ``p``：该 consumer 的 ``struct pinctrl`` handle。
* ``default_state``：默认运行状态。
* ``init_state``：probe 阶段的初始状态，可选。
* ``sleep_state``、``idle_state``：启用电源管理时可选的低功耗/空闲状态。

``pinctrl_bind_pins()`` 的主要动作是申请 handle、查找状态并选择状态。没有
``default`` 状态是允许的；如果 pinctrl provider 尚未注册，可能返回
``-EPROBE_DEFER``，让设备稍后重试。``init`` 状态不是必需项：不存在时直接选择
``default``。若存在 ``init``，probe 成功后 ``pinctrl_init_done()`` 只有在当前状态
仍是 ``init`` 时才切到 ``default``；驱动若已自行选择其他状态，不会被覆盖。

### ``add_setting()`` 做什么

在 Linux v6.17.7 中函数名是单数 ``add_setting()``，定义在
``drivers/pinctrl/core.c``；没有名为 ``add_settings()`` 的对应函数。
``create_pinctrl()`` 遍历匹配 consumer 的 pinctrl map，并逐项调用它：

1. 按 ``map->name`` 查找或创建 ``pinctrl_state``。
2. 为普通 mux/config map 分配 ``pinctrl_setting``。
3. 找到该 map 对应的 ``pinctrl_dev``。
4. 按 map 类型调用 ``pinmux_map_to_setting()`` 或
   ``pinconf_map_to_setting()``，把 function/group 或 pin 配置转换成内部选择器。
5. 将 setting 挂到 ``state->settings`` 链表。

这一步是在建立软件表示，**不是立即写硬件寄存器**。状态真正激活时，调用
``pinctrl_select_state()``，再由 core 提交 mux/config setting 并调用 provider
操作集中的回调。

Runtime state 切换
------------------

驱动需要运行时在不同 pinmux 状态间切换时，通常在 probe 中获取 handle 和状态，
随后在允许睡眠的上下文调用 ``pinctrl_select_state()``：

.. code-block:: c

    struct pinctrl *p;
    struct pinctrl_state *pins_default, *pins_sleep;

    p = devm_pinctrl_get(dev);
    if (IS_ERR(p))
        return PTR_ERR(p);

    pins_default = pinctrl_lookup_state(p, PINCTRL_STATE_DEFAULT);
    if (IS_ERR(pins_default))
        return PTR_ERR(pins_default);

    pins_sleep = pinctrl_lookup_state(p, PINCTRL_STATE_SLEEP);
    if (IS_ERR(pins_sleep))
        return PTR_ERR(pins_sleep);

    return pinctrl_select_state(p, pins_sleep);

通常让 device core 处理默认状态即可；只有确实需要运行时改变状态或使用非默认
状态时，驱动才需要主动管理 handle。pinctrl 负责复用选择和 pinconf；GPIO consumer
API 负责 GPIO 线路方向/逻辑电平，两者相关但职责不同。

源码阅读入口
------------

1. ``Documentation/driver-api/pin-control.rst``：阅读 pin controller、pin group、
   pinconf、consumer 请求与 runtime pinmuxing。
2. ``Documentation/devicetree/bindings/pinctrl/pinctrl-bindings.txt``：阅读客户端
   ``pinctrl-names``、``pinctrl-N`` 通用约定。
3. ``include/linux/pinctrl/pinctrl.h``：查看 ``pinctrl_desc``、``pinctrl_ops``。
4. ``include/linux/pinctrl/pinmux.h`` 与 ``pinconf.h``：查看 mux/config 操作集。
5. ``include/linux/pinctrl/devinfo.h``：查看 ``dev_pin_info``。
6. ``drivers/pinctrl/pinctrl-rockchip.c``：从 ``rockchip_pinctrl_probe()``、
   ``rockchip_pinctrl_register()`` 追踪 provider。
7. ``drivers/base/dd.c`` 与 ``drivers/base/pinctrl.c``：追踪 probe 前后的自动选态。
8. ``drivers/pinctrl/devicetree.c``、``drivers/pinctrl/core.c``：追踪 DTS 转 map、
   ``add_setting()`` 及 state 激活。
9. ``arch/arm64/boot/dts/rockchip/rk3568-radxa-cm3i.dtsi``：查看实际客户端/provider
   DTS 示例；这是 Radxa CM3I 示例，不代表用户的具体板卡。
