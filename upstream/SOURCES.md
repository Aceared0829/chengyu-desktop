# KDE 源码基线

澄屿的 Plasma Workspace、Plasma Desktop 和 KWin 源码来自 KDE 6.8.3。以下目录是固定提交的完整文件树，作为本仓库的普通文件维护。澄屿改动可直接提交到本仓库。

| 目录 | 上游标签 | 提交 |
| --- | --- | --- |
| `plasma-workspace/` | [v6.8.3](https://github.com/KDE/plasma-workspace/tree/v6.8.3) | `4302f699329ebb155097beaab2d5aabbb21e33b3` |
| `plasma-desktop/` | [v6.8.3](https://github.com/KDE/plasma-desktop/tree/v6.8.3) | `b1ab0f473fa41e6758d3fcc9ebb594993e71e480` |
| `kwin/` | [v6.8.3](https://github.com/KDE/kwin/tree/v6.8.3) | `3e528155d822d41285a509d09751a88fa956267f` |

各组件保留上游版权声明、SPDX 标识和许可证文件。KDE Frameworks、libplasma、Qt、Breeze、Dolphin、Konsole 等目前作为外部依赖使用。

澄屿自行发布这三项组件。上游安全和兼容修复由项目评估后手动移植，记录来源提交，并在测试会话验证。发行版构建需要另外固定外部依赖及其版本，避免 Qt 或 Frameworks 的更新与澄屿构建产物不兼容。
