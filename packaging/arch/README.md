# Arch/CachyOS 独立桌面包

从检出的源码构建，所需工具与依赖由 `PKGBUILD` 声明。在 `packaging/arch/` 中运行 `makepkg -s`。发布构建可以通过 `CHENGYU_SOURCE_DIR` 指向另一个待打包的源码目录。使用优化版 CachyOS 工具链时，可以设置 `CHENGYU_GLIBC_CRT_DIR` 指向同版本的 Arch Linux 通用 x86-64 glibc 启动对象目录。

软件包提供 Plasma 6.8.3 的 `kwin`、`plasma-workspace` 和 `plasma-desktop` 兼容接口。pacman 会在安装时处理这三个同名发行版包的冲突。澄屿的默认配置和原生系统设置位于 `/opt/chengyu-desktop`，会话通过 `chengyu.desktop` 注册。系统设置分类、翻译、Plasma 库、KDE Frameworks 和 PowerDevil 由运行时软件包提供。

单独部署桌面时，用 `sudo pacman -U ./chengyu-desktop-1.1.3-1-x86_64.pkg.tar.zst` 安装已验证签名的软件包。若系统仍装有上述三个发行版包，在同一次安装事务中确认替换即可。已安装澄屿运行库套件的用户需要在同一次事务中安装桌面包和 `chengyu-runtime 6.8.3-20`。保存正在进行的工作后，重新登录澄屿会话即可加载新版桌面组件。

请在虚拟机验证软件包的安装事务、SDDM 登录、窗口管理、锁屏和电源设置。一台用于验证独立安装的系统应当没有安装原版的三个桌面包。开发和测试默认使用虚拟机。

首次登录沿用用户的 `XDG_CONFIG_HOME`（默认是 `~/.config`）。已有 `chengyu-desktop` 配置子目录的用户继续使用原目录，并可读取标准目录中的现有配置。软件包把默认值安装到自己的目录。已有输入法及其配置优先。已安装 WowType 的 Fcitx5 用户在没有输入法分组时，可以使用澄屿提供的英文键盘与 WowType 默认组。

[澄屿运行库与应用套件](suite/README.md)提供首次安装和成对升级的命令。
