# Arch/CachyOS 独立桌面包

从检出的源码构建，所需工具与依赖由 `PKGBUILD` 声明。在 `packaging/arch/` 中运行 `makepkg -s`。发布构建可以通过 `CHENGYU_SOURCE_DIR` 指向另一个待打包的源码目录。使用优化版 CachyOS 工具链时，可以设置 `CHENGYU_GLIBC_CRT_DIR` 指向同版本的 Arch Linux 通用 x86-64 glibc 启动对象目录。

软件包提供 Plasma 6.8.3 的 `kwin`、`plasma-workspace` 和 `plasma-desktop` 兼容接口。pacman 会在安装时处理这三个同名发行版包的冲突。澄屿的默认配置和应用入口位于 `/opt/chengyu-desktop`，会话通过 `chengyu.desktop` 注册。Plasma 库、KDE Frameworks、系统设置和 PowerDevil 由各自的共享软件包提供。

从首版 Beta 升级时，用 `sudo pacman -U ./chengyu-desktop-1.0.0beta-2-x86_64.pkg.tar.zst` 安装已验证签名的软件包。若系统仍装有上述三个发行版包，在同一次安装事务中确认替换即可。保存正在进行的工作后，重新登录澄屿会话即可加载新版桌面组件。

请在虚拟机验证软件包的安装事务、SDDM 登录、窗口管理、锁屏和电源设置。一台用于验证独立安装的系统应当没有安装原版的三个桌面包。开发和测试默认使用虚拟机。用户配置位于 `~/.config/chengyu-desktop`，设置由软件包的默认层和用户本地设置组成。
