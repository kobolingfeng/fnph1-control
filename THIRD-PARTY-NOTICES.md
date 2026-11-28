# 第三方组件

## PawnIO IntelMSR

`pawnio/IntelMSR.bin` 是 PawnIO.Modules 0.2.12 发布的签名模块。资源编译器会将它嵌入 EXE，用于在安装 PawnIO 的系统上读写受支持的 CPU 功耗上限。

Copyright (C) 2025 namazso. IntelMSR 采用 **LGPL-2.1-or-later**。仓库随附许可证和对应版本的上游源码，归档保留各文件的原始版权声明。[许可证](pawnio/COPYING) · [对应源码](pawnio/PawnIO.Modules-0.2.12-source.zip) · [上游模块](https://github.com/namazso/PawnIO.Modules/blob/0.2.12/IntelMSR.p)

`IntelMSR.bin` 的 SHA-256 为 `30a5a302283de1e080dfee99e686eca91d7e53e911095cb91a320fb961f1ce12`。重编译控制台时，`fan.rc` 从上述路径读取模块。驱动和 PawnIOLib 由用户通过官方安装程序安装。[PawnIO 官网](https://pawnio.eu/)
