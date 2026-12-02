# KDE 源码基线

澄屿的合成器、工作区和桌面组件以 KDE 6.8.3 的完整文件树为起点。下面记录初始导入版本，三个组件的后续开发都在本仓库进行。

| 澄屿源码目录 | 原组件与版本 | 导入提交 |
| --- | --- | --- |
| [src/compositor](../src/compositor) | [KWin v6.8.3](https://github.com/KDE/kwin/tree/v6.8.3) | `3e528155d822d41285a509d09751a88fa956267f` |
| [src/workspace](../src/workspace) | [Plasma Workspace v6.8.3](https://github.com/KDE/plasma-workspace/tree/v6.8.3) | `4302f699329ebb155097beaab2d5aabbb21e33b3` |
| [src/desktop](../src/desktop) | [Plasma Desktop v6.8.3](https://github.com/KDE/plasma-desktop/tree/v6.8.3) | `b1ab0f473fa41e6758d3fcc9ebb594993e71e480` |
| [src/settings](../src/settings) | [System Settings v6.8.3](https://github.com/KDE/systemsettings/tree/v6.8.3) 的应用源码 | `d407ead7085f4593db83a5b767c7f2d767e71b3c` |

各组件保留上游版权声明、SPDX 标识和许可证文件。KDE Frameworks、libplasma、Qt、Breeze、Dolphin、Konsole 等目前作为外部依赖使用。

澄屿会话运行自行构建的系统设置应用。分类数据、翻译、运行器和独立设置模块由发行版的运行时软件包提供。

上游安全和兼容修复由项目评估后手动移植，记录来源提交，并在测试会话验证。发行版构建需要固定外部依赖及其版本，避免 Qt 或 Frameworks 的更新与澄屿构建产物不兼容。
