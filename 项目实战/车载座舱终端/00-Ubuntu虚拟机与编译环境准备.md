# Ubuntu 虚拟机与车载项目编译环境准备

> 当前状态：用户已验证 Ubuntu 虚拟机可用，FileZilla 可用于文件传输，并已在虚拟机中创建自己的工程路径。新写的 DTS、Linux 驱动和应用代码在 Ubuntu 虚拟机中使用 VS Code 完成；Windows 工作区保存参考工程、手册和学习记录。练习目录的具体路径以用户虚拟机中的实际路径为准。
>
> 依据：正点原子《I.MX6U 虚拟机使用参考手册 V1.3》。本指南把手册内容映射到 KEY0 输入驱动项目；不代表板端当前运行内核已确认。

## 1. 先弄清楚我们要编译什么

本项目的目标链路是：

~~~text
DTS 描述 KEY0
  → 编译匹配板子的 DTB
  → 编译自己的 platform/input 驱动模块
  → 在开发板加载并验证
  → evdev 用户态程序读取按键
  → Qt 应用响应
~~~

Ubuntu 虚拟机是开发主机，开发板是运行目标。Ubuntu 的 GCC、内核和 uname 输出都属于虚拟机，不能代替开发板的运行版本。

现在先做按键驱动和 Qt 应用；暂时不需要编译 U-Boot、根文件系统或烧写整套出厂镜像，也不需要配置 Camera、OpenCV 等无关组件。

## 2. 虚拟机安装时的关键选项

手册第 1 章的设置建议：

| 项目 | 手册建议 | 为什么 |
|---|---|---|
| VMware | 手册以 Workstation Pro 15.5 为例 | 其他版本若能正确启动镜像也可继续使用 |
| Ubuntu 镜像 | ubuntu16_imx6ull.iso | 镜像预装编译器、内核源码、Qt 和网络工具 |
| CPU | 建议 4 核 | 编译内核时减少等待 |
| 内存 | 建议 4 GB 以上 | 编译和桌面运行更稳定 |
| 虚拟磁盘 | 推荐 100 GB，至少 50 GB | 安装完成约占 40 GB，源码和构建产物还会继续占空间 |
| 网络 | 手册示例为 Bridged 桥接 | 便于 Ubuntu、Windows 和开发板互通 |
| USB | USB 控制器兼容性设为 USB 3.0 | 后续使用读卡器等 USB 设备 |

安装启动后若出现引导菜单，选择第二项 Boot system installer；第一项 Boot Live system 是临时体验系统，不会保存安装结果。安装账户用户名必须是 alientek，密码可以自行设置并记住；安装分区选择 ext4 根目录，勾选导入镜像中的用户配置和数据，并把 GRUB 安装到虚拟磁盘 /dev/sda。不要把虚拟机装到 U 盘或移动硬盘。

如果你现在还在安装界面，优先核对三项：选的是 installer、用户名是 alientek、导入镜像数据选项已勾选。

## 3. 首次登录：只检查，不先升级

打开 Ubuntu 终端运行：

~~~sh
whoami
lsb_release -a
pwd
df -h /
gcc --version
command -v arm-linux-gnueabihf-gcc
arm-linux-gnueabihf-gcc --version
ls -ld ~/alpha ~/linux
~~~

预期至少能确认：

- 登录用户是 alientek，家目录为 /home/alientek。
- 系统为 Ubuntu 16.04。
- 根文件系统有足够剩余空间。
- 教程交叉编译器 arm-linux-gnueabihf-gcc 可找到，手册记录的版本为 4.9.4。
- ~/alpha、~/linux 等镜像目录存在。

如果某条命令提示文件或工具不存在，先记录原样输出；不要立刻从网上安装另一个同名编译器覆盖环境。也先不要执行整机 apt upgrade：这个镜像里的 Qt、编译器、交叉工具链和教程源码是成套准备的。

## 4. 两套交叉工具链不能混用

手册第 2.2 节将镜像内的工具链分成两类：

| 工具链 | 典型命令/位置 | 用途 |
|---|---|---|
| 教程工具链 | arm-linux-gnueabihf-gcc，版本 4.9.4 | 教程内核、U-Boot、驱动例程和教程源码 |
| 出厂系统工具链 | 先 source /opt/fsl-imx-x11/4.1.15-2.1.0/environment-setup-cortexa7hf-neon-poky-linux-gnueabi，再使用 arm-poky-linux-gnueabi-gcc | 编译配套出厂内核、出厂 Qt 程序以及针对出厂系统的组件；手册记录 GCC 5.3.0 |
| Ubuntu 本机工具链 | gcc，版本 5.4 | 编译运行在 Ubuntu 虚拟机本身的程序，不是 ARM 开发板程序 |

工具链选择依据是目标系统的内核/运行库，不是文件名里都带 ARM。环境脚本 source 后只影响当前终端；新开终端要重新 source。编译模块前还要匹配目标内核的源码、配置和构建目录。

手册同时提到两类内核：

- 教程内核源码路径示例：~/alpha/alientek-zzk/kernel-zzk/linux-imx-rel_imx_4.1.15_2.1.0_ga_alientek，配教程工具链。
- 出厂系统内核位于 ~/alpha/alientek-alpha 下，配套版本和构建脚本不同，应按其出厂环境交叉编译器构建。
- 虚拟机自带源码不一定等于开发板当前正在运行的源码。开发板版本可能已被更新；模块必须针对板端实际内核构建。

## 5. 建立自己的 Ubuntu 工程目录

保留厂商源码作为只读参考，新代码放单独的练习工程，例如：

~~~sh
mkdir -p ~/projects/vehicle-terminal-key/{dts,driver,app,notes}
cd ~/projects/vehicle-terminal-key
pwd
~~~

不在 ~/alpha/alientek-zzk 或 ~/alpha/alientek-alpha 供应商源码树里直接试验。后续只复制本项目需要的 DTS 片段、头文件或源码到练习工程；完整编译内核时再使用对应厂商源码树或其副本。

Windows 的参考工程放在 F: 工作区。文件要进 Ubuntu 时，可使用 VMware 共享目录或手册预置的 Samba 共享；确认共享路径后再复制。先不要为了文件互传关闭整台主机防火墙。手册中的 Samba 示例要求 Ubuntu/Windows 网络可达，但具体共享服务和防火墙规则按实际网络环境检查。

## 6. 先验证 Ubuntu 网络

在 Ubuntu 执行：

~~~sh
ip -br addr
ip route
~~~

桥接网络下，Ubuntu 通常会从当前局域网获得 IP。稍后可验证 Windows 与 Ubuntu 互 ping；开发板要走网络调试时，还需 Ubuntu 和开发板在可互通的网段。手册指出虚拟机镜像已预置 TFTP、NFS 等工具，但网络地址和网卡名需按你的实际环境配置，不能照抄手册里的示例 IP。

桥接在某些 Wi-Fi 或公司网络下可能拿不到地址。若发生这种情况，先记录 VMware 网络模式、Ubuntu 的 ip -br addr 和 ip route，再调整网络模式；不要继续配置静态地址猜测网络。

## 7. 为驱动编译确认目标内核

在开发板终端执行，记录输出：

~~~sh
uname -a
cat /proc/version
tr -d '\000' < /proc/device-tree/model
~~~

把开发板的结果与 Ubuntu 中的内核源码版本、配置和交叉工具链进行匹配。手册配套镜像示例有 Linux 4.1.15；工作区另有 Linux 4.9.88。仅凭板卡型号、手册版本或 Ubuntu 内核版本，都不能断定板端当前版本。

匹配完成后，才确定：

1. 使用教程工具链还是出厂系统工具链。
2. 外部模块的 KDIR 指向哪个内核构建目录。
3. DTS 从哪份板级 .dts 派生、输出哪个 .dtb。
4. 驱动模块如何传到板端验证。

暂时只在 Ubuntu 编译和检查产物；不写入 /boot、不替换 DTB、不烧录 SD 卡或 eMMC。先通过文件名、file、modinfo、dtc 等方式确认产物，再讨论部署。

## 8. KEY0 项目的编译顺序

我们不会一上来就整编内核，而按每一步的输入/输出学习：

| 步骤 | Ubuntu 中的工作 | 需要看到的结果 |
|---|---|---|
| 1. DTS 练习 | 在练习目录中写 KEY0 节点；先解释 compatible、pinctrl、key-gpios、GPIO 极性和 keycode | 形成可评审的 DTS 片段；尚不烧写 |
| 2. DTB 编译 | 在目标内核源码树中编译对应板级设备树 | 生成预期的 DTB，并确认文件确实来自目标 DTS |
| 3. 驱动骨架 | 写最小 platform_driver 和 OF 匹配表，probe 中只验证设备匹配和属性读取 | 模块能按匹配内核构建；probe 日志能证明绑定 |
| 4. GPIO/IRQ/input | 逐步申请 GPIO、申请 IRQ、注册 input_dev、上报按键事件 | evtest 或小程序能看到 KEY0 按下/松开 |
| 5. Kbuild | 先作为外部模块编译；再解释 Kconfig/内核 Makefile 如何将驱动集成进内核 | 得到与目标内核匹配的 .ko；记录 ARCH、CROSS_COMPILE、KDIR |
| 6. 用户态与 Qt | 先写 evdev C 读取器，再接入 Qt 界面 | 按键事件从驱动到应用形成闭环 |

手册中整编教程内核的示例使用 mx6ull_alientek_emmc.sh 或 mx6ull_alientek_nand.sh；这只是相应教程源码树的整内核构建流程，不是外部模块的通用命令。等确认板端内核和 Ubuntu 源码树后，再决定是否需要整编内核。

## 9. 文件传输与 Qt 套件

手册介绍 Ubuntu 与 Windows 之间可通过预置 Samba 共享互传文件。后续会把需要的参考源码复制进 Ubuntu 的练习目录；驱动、DTS 和 Qt 新代码仍以 Ubuntu 中的版本为准。

镜像的 Qt Creator 预置了不同 Kits：

- Desktop Qt 5.12.9 GCC 64bit：运行在 Ubuntu 虚拟机上。
- ATK-I.MX6U：面向开发板配套出厂系统。
- Arm-Qt5.12.9：面向移植了 Qt 的 BusyBox 系统。
- IMX6U-rsync：网络通畅时用于远程调试。

KEY0 项目初期不需要 Qt Creator。先完成设备树和驱动；到应用阶段，再确认板端 Qt 根文件系统属于哪种环境，然后选择匹配 Kit。不能用 Desktop Kit 生成的 x86-64 程序直接在 ARM 板上运行，也不能把 ATK Kit 生成的 ARM 文件当作 Ubuntu 可执行文件。

## 10. 当前进度和下一步

Ubuntu 虚拟机和 FileZilla 文件传输已由用户确认可用。接下来在虚拟机中用 VS Code 打开自己的练习目录；从 Windows 工作区选取需要阅读的完整项目源码，通过 FileZilla 传入该目录。首次环境检查命令仍建议运行并保存输出；随后核对板端 uname/version 和工具链。

收到这些结果后，下一步是从现有 DTS 练习 KEY0 节点，再写第一个 platform_driver。每一步先讲概念和函数，再写少量代码、编译并查看结果。

## 来源与边界

- 正点原子《I.MX6U 虚拟机使用参考手册 V1.3》：安装与网络（第 1 章，印刷页 8–24）、目录/工具链（第 2 章，印刷页 25–28）、Windows/Ubuntu 文件互传（第 3 章，印刷页 29–31）、出厂与教程源码编译（第 4–5 章，印刷页 32–37）、Qt 套件（第 7–8 章，印刷页 41–57）。
- 版本与工具链信息是手册对预装镜像的描述，不保证与你的开发板当前固件一致。
- 当前没有在 Ubuntu 虚拟机或开发板执行这些命令；只做了手册与现有项目的静态整理。
