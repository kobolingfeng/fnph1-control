# FNPH1 Control · 散热与功耗控制台

适用于 FEVM FNPH1 的原生 x64 Windows 应用。双击 `FNPH1-Fan.exe`，同意 Windows 管理员提示即可读取风扇转速、CPU 温度和封装功耗。首次运行会在当前用户桌面创建“FNPH1 设备控制台”快捷方式，指向当前 EXE。手动删除后，后续启动不会重建。界面每秒更新，趋势图显示最近一分钟。手动打开时从监测模式开始。开启自启后，登录时会在托盘恢复上一次成功应用的设置。风扇与功耗分别应用、分别恢复。可用 Tab 切换控件，用方向键微调滑块，用空格按下按钮。

[下载最新版 Windows x64 EXE](https://github.com/kobolingfeng/fnph1-control/releases/latest/download/FNPH1-Fan.exe) · [所有版本](https://github.com/kobolingfeng/fnph1-control/releases) · [设置界面](docs/images/settings.png)

![FNPH1 控制台实机界面](docs/images/dashboard.png)

已在 FEVM FNPH1（Intel Core Ultra X7 358H，BIOS 1.08）上验证传感器读取、手动调速和功耗限额回读。风扇接口与机型固件有关。

## 风扇

选择 30% 至 100% 的目标占空比，点击“应用转速”。上方显示实测 RPM。动画按实测 RPM 连续变速，在本机常用的 2500 至 3600 RPM 区间拉开视觉速度。橙色叶尖每绕一圈代表一次画面旋转，加速时叶尖拖影变长，减速时变短。转速为零或读数中断时停转，窗口最小化时暂停绘制。“恢复自动”将风扇交回固件。手动期间 CPU 温度达到 90 °C、监测失败或连续 5 秒读到零转速时，控制器会尝试恢复自动。

![两档实测 RPM 对应的风扇动画](docs/images/fan-rpm.gif)

## CPU 封装功耗

功耗来自 Windows 的 Intel RAPL 封装传感器，涵盖处理器封装内的计算与图形等单元。数值是采样区间平均值。在“处理器功耗”中点选“持续 PL1”“短时 PL2”或“免驱调频”。调整滑块并点击“应用功耗”，图上的虚线表示当前选中模式的设定值。轻载时，实际功耗可以低于目标。

- **免驱软件调频**。可设置 10 至 50 W。应用复制当前 Windows 电源方案，根据实测瓦数调节三个处理器效率类别的频率上限。原方案中已有的频率限制继续有效。短暂失去封装功耗读数时保持现有频率上限，读数恢复后继续调节。短时功耗可以超过目标，GPU 等负载也可能使 CPU 调频无法达到所选瓦数。界面显示当前调节上限。
- **可选 PawnIO 硬件限额**。系统安装 PawnIO 后，应用会加载其官方签名 IntelMSR 模块。硬件模式分别编辑持续上限 PL1 和短时上限 PL2，逐次读回，界面列出两者的寄存器值。每次只更新所选上限的瓦数与启用位，保留时间窗和其他位。降低两项时先降 PL1，升高两项时先升 PL2。设置范围为 10 至 50 W，已启用的 PL1 不能高于 PL2。只降低 PL1 时，短时功耗仍可能达到 PL2。固件锁定时，仍可选择免驱调频。安装驱动后也可手动选择免驱模式。临时缺少瓦数读数时，已写入的 PL1 和 PL2 继续有效。[PawnIO 官方网站](https://pawnio.eu/) · [官方模块 0.2.12](https://github.com/namazso/PawnIO.Modules/blob/0.2.12/IntelMSR.p)
- **恢复**。点击“恢复系统”或“恢复原值”，或正常退出，会还原本次应用前的设置。用户在其他工具里主动切换电源方案或改动硬件限额时，应用优先保留外部选择。软件调频使用的临时方案会在释放时删除。

点击关闭按钮（×）会把窗口收进任务栏通知区域。点击托盘里的风扇图标可重新打开，右键选择“退出并恢复系统”会退出并交还控制权。点击最小化按钮会保留任务栏窗口。两种情况下后台都继续采样、调节和检查风扇保护条件。睡眠时程序尝试释放会话设置，收到 Windows 唤醒通知后，会在设备就绪时恢复睡眠前正在用的设置。

后台控制进程由同一个 EXE 启动。主窗口意外退出时，它会尝试释放风扇和功耗设置。强制结束整个进程树会中断清理。软件调频可在下次打开时恢复原方案。硬件 PL1、PL2 的原值由运行中的控制进程保存，风扇支持重新打开后点击“恢复自动”。


![实测功耗与温度驱动的图形效果](docs/images/instruments.gif)

## 设置

五档核心策略可在主页底部直接切换，也可在右上角的“设置”中调整，两处显示同一生效状态。橙色和青绿色条分别显示性能核和能效核，每格对应一颗物理核心。占用率来自 Windows 的逐逻辑处理器采样，同一物理核心的线程读数取平均。

- **图形动画**默认开启。风扇转速驱动扇叶，实测 CPU 封装瓦数控制芯片内点亮的单元和走线电流，CPU 温度控制散热片颜色和热流。核心面板的亮条长度随实测占用率更新，扫光速度随对应核心组的负载变化。关闭动画后继续显示实时数值和占用条，扇叶、电流、热流与扫光停止运动。选项保存在当前用户的 Windows 注册表。
- **开机自启**默认关闭。开启后，当前账户登录 Windows 时，控制台会在通知区域启动。设备就绪后自动恢复上次成功应用的手动风扇、功耗和核心调度设置。仅移动滑块不会保存。正常退出会还原本次会话的系统设置，并保留下次登录用的配置。在界面点击“恢复自动”“恢复系统 / 恢复原值”或“跟随系统”，可分别清除对应的登录配置。应用将已启用的 EXE 复制到 Program Files 的专用目录，并注册仅针对该账户的交互式登录任务。关闭开关会移除任务；若副本仍在运行，该次可能保留副本文件。更换新版 EXE 后，在新版里关闭再打开开关即可更新自启副本。登录触发器采用 Windows 任务计划程序。[Microsoft 登录触发器说明](https://learn.microsoft.com/en-us/windows/win32/taskschd/logontrigger-userid)

- **核心调度**提供五档。“优先性能核”和“优先能效核”设置线程放置偏好。“仅性能核”和“仅能效核”针对受该电源策略管理的线程设置核心类别约束。Windows 在接电和使用电池时均应用所选的长线程和短线程策略。所有物理核心保持在线。在本机对普通测试线程采样时，两个限定档均出现过跨核调度，短任务尤其明显。“跟随系统”恢复原电源方案的策略，已应用的免驱功耗目标继续生效。已有的三档登录配置可直接沿用。[GPD 体感助手的五档策略说明](https://www.softwincn.com/newsinfo/8130127.html) · [微软长线程调度策略](https://learn.microsoft.com/en-us/windows-hardware/customize/power-settings/configuration-for-hetero-power-scheduling-schedulingpolicy) · [微软短线程调度策略](https://learn.microsoft.com/en-us/windows-hardware/customize/power-settings/configuration-for-hetero-power-scheduling-shortschedulingpolicy)

## 编译

1. 解压 [LLVM-MinGW 的 Windows x64 UCRT 工具链](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261117)。
2. 把工具链的 `bin` 目录加入当前命令行的 `PATH`。
3. 在源码目录运行 `build.cmd`，即可生成单个 `FNPH1-Fan.exe`。保留 `pawnio` 子目录，以便资源编译器嵌入签名模块。

应用使用 Win32、GDI、WMI、PDH 和 Windows 电源管理 API。界面先打开，采样和硬件连接在后台进行。源码包的 `pawnio` 目录包含上游签名模块、对应版本源码和 LGPL-2.1-or-later 许可证。驱动和 PawnIOLib 由官方安装程序提供，应用按需加载。

## 开源许可

应用原创代码与界面资源采用 **GNU GPL 第 3 版（GPL-3.0-only）**。内置的 PawnIO IntelMSR 模块保留上游的 LGPL-2.1-or-later 许可证。[GPL-3.0 正文](LICENSE) · [第三方组件与对应源码](THIRD-PARTY-NOTICES.md)
