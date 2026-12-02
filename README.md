# 澄屿桌面 · Chengyu Desktop

澄屿基于 KDE Plasma 和 KWin，使用原生桌面组件提供顶部全局菜单、底部 Dock、快速搜索和自由叠放的窗口。澄屿自行维护默认体验和核心源码版本。

澄屿桌面及其应用由 ChengYuLinux 维护。 [下载稳定版](https://github.com/ChengYuLinux/chengyu-desktop/releases/latest) · [安装与升级](docs/install.md) · [Install in English](docs/install.en.md) · [应用源码](https://github.com/ChengYuLinux)

发行包面向兼容的 x86-64 Arch Linux 和 CachyOS。首次使用、从旧版升级和通过虚拟机试用的步骤都在安装指南里。

## 仓库结构

```text
src/
├── compositor/   窗口管理、合成与玻璃效果
├── workspace/    桌面外壳、面板、全局菜单和工作区服务
├── desktop/      启动器、桌面组件和设置模块
├── settings/     系统设置应用和导航界面
├── common/       共享外观组件、玻璃材质和快捷键读取
└── terminal/     Konsole 启动入口
defaults/         首次登录布局、主题、配色和品牌资源
sessions/         澄屿会话入口
scripts/          构建、资源安装和预览入口
docs/             源码基线与开发文档
```

核心组件和系统设置应用在 `src/` 下共同维护。初始导入的 KDE 版本和提交记录在[源码基线](docs/source-baseline.md)。

## 当前默认布局

- 顶栏贴边、半透明，高度为 32 逻辑像素，依次显示应用总览、全局菜单、图标任务区、系统托盘和时钟。
- Dock 居中浮动，按内容调整长度并自动隐藏，厚度为 66 逻辑像素。默认固定系统设置、文件管理器、下载、浏览器和终端。右侧有回收站、搜索和应用总览。
- 桌面区域默认留空，用户可以自行添加小组件。
- `Meta+R` 打开 KRunner。`Meta+Space` 或 `Meta+A` 打开应用总览。`Meta` 或 `Meta+Tab` 打开窗口总览。`Alt+Tab` 向前切换窗口，`Alt+Shift+Tab` 反向切换。
- `Meta+方向键` 把窗口贴到对应半屏。接着按垂直方向可以贴到一角。再次按窗口已贴住的方向会恢复为悬浮窗口。
- `Meta+Q` 或 `Alt+F4` 关闭窗口。`Meta+M` 最大化，`Meta+H` 最小化，`Meta+F11` 切换全屏。`Meta+F` 打开文件管理器，`Meta+T` 打开终端，`Meta+Shift+R` 启动区域录屏。
- `Meta+1` 至 `Meta+9` 切换到现有工作区，`Meta+Shift+数字` 把当前窗口移到指定工作区，`Meta+0` 切到前一个工作区。动态工作区在最后一个有窗口的桌面后保留一个空桌面，最多自动扩展到九个。只回收末尾多余的空桌面，当前所在的桌面会等到离开再回收。
- 系统设置的全局主题页提供澄屿亮色、暗色、亮色玻璃和暗色玻璃四套预设。顶栏、底栏、Dock、托盘弹窗、通知、系统设置和由 KWin 绘制的窗口标题栏随预设切换材质。
- 首次登录默认使用澄屿暗色玻璃。也可以在系统托盘的「亮度和色彩」里直接切换四套预设，选好的主题会在下次登录时保留。
- 澄屿会话由 KWin 绘制的窗口统一使用澄屿装饰。四套预设的标题栏左上角都使用红色关闭、黄色最小化和绿色最大化或还原按钮。鼠标使用 WhiteSur-cursors 指针，安装澄屿的设备需要同时安装这套指针。
- Konsole 随澄屿预设启动。亮色玻璃使用偏白底色和深色文字，暗色玻璃使用深蓝底色和浅色文字。

两套玻璃主题使用 76% 的底色不透明度和轻模糊，控制亮背景透过玻璃后的亮度。玻璃底色、文字和边线定义在 [glass.ini](defaults/appearance/glass.ini)，安装时从同一份配置生成桌面表面和 Konsole 配色。

[默认主题包](defaults/org.chengyu.desktop)保存首次登录布局和外观。

## 开机与登录

澄屿的 SDDM 登录页、登录后的 KSplash 动画和 Plymouth 开机画面使用同一枚澄屿图标和深蓝底色。登录页和 KSplash 随系统语言显示「澄屿桌面」或 `Chengyu Desktop`，Plymouth 同时显示中英文。澄屿 SDDM 主题直接选择澄屿会话。澄屿 KSplash 主题加载失败时，桌面会跳过启动动画。

`scripts/build.sh` 会把主题和 Wayland 会话文件放进构建的安装目录。要在使用 SDDM 的测试系统登记澄屿会话并启用登录主题，在下次启动显示管理器前安装：

```bash
sudo scripts/install-startup-branding.sh sddm "$PWD/build/install"
```

自定义了 `CHENGYU_PREFIX` 时，用实际的构建安装目录替换上面的路径。安装脚本默认检查执行 `sudo` 的账号能否启动会话。使用独立测试账号时，请将该账号作为最后一个参数，并将 `CHENGYU_PREFIX` 设为该账号可访问的目录后构建。安装脚本会提示覆盖主题选择或主题目录的 SDDM 配置。KSplash 使用澄屿会话自带的默认配置。验收虚拟机启用了自动登录时，注销后可以查看登录页。

在 systemd 图形启动中，Plymouth 会先释放显示设备并保留最后一帧，澄屿会话的 KWin 在启动动画出现前使用同色底面。

在已安装 Plymouth 且使用 mkinitcpio 的测试系统中，将 `plymouth` 加到 `/etc/mkinitcpio.conf` 的 `HOOKS`，放在 `udev` 或 `systemd` 之后。有磁盘解锁钩子时，将 Plymouth 放在解锁钩子前。给内核命令行加上 `quiet splash`，再安装主题并重建启动镜像：

```bash
sudo scripts/install-startup-branding.sh plymouth "$PWD/build/install"
sudo plymouth-set-default-theme chengyu
sudo mkinitcpio -P
```

QEMU 验收脚本从虚拟机目录直接加载内核和 initramfs。将包含澄屿 Plymouth 主题、`plymouth` 钩子和 QEMU 显卡驱动的匹配镜像放到该目录，命名为 `initramfs-chengyu.img`，下次启动会使用它。现有 `-vga std` 配置使用 `bochs` 驱动。指定 `scripts/start-vm.sh --source-defaults --branded-boot` 可以在启动前检查这份镜像是否存在。目录里只有 `initramfs-readable.img` 时，普通启动继续使用这份镜像。

## 在 CLion 中开发

在 CLion 打开仓库根目录，选择 `clion` CMake 预设。该预设索引和构建合成器、工作区、桌面组件、系统设置和共享外观插件，用 Ninja 把构建产物放在 `build/clion`。完整会话安装仍可使用 `scripts/build.sh`。

```bash
cmake --preset clion
cmake --build --preset clion
```

## 验证

在独立测试账户或虚拟机中，用同一安装目录构建组件和默认资源。以下命令从仓库根目录执行。

```bash
scripts/build.sh
```

构建脚本分别构建合成器、工作区、桌面组件、系统设置和共享外观，默认将产物集中安装到 `build/install/`。组件各自的 CMake 缓存放在 `build/components/`。在 Wayland 会话中运行 `scripts/preview.sh` 时，预览默认读取同一个安装目录。

从空配置登录澄屿会话，检查顶栏是否随 Dolphin 和 Konsole 的焦点切换菜单、Dock 是否按预期隐藏和出现、KRunner 能否呼出、常规窗口能否叠放。修改一项用户设置后重新登录，检查它能否保留。

已准备源码验收虚拟磁盘的机器，可以用 `scripts/start-vm.sh` 打开该虚拟机。每次启动都会增量构建当前工作区，并把这次的安装产物作为只读磁盘挂载到虚拟机的澄屿安装目录。若虚拟机正在运行，脚本在构建完成后请求它正常关机，再用新的构建启动。虚拟机磁盘和启动文件位于 `~/.local/share/chengyu-source-vm`。之前的 `--source-defaults` 命令仍然有效。

若 `~/Projects/ChengYuLinux/build` 已配置好发行套件九款应用的 CMake 构建，验收机也会增量同步这些应用。用 `CHENGYU_SUITE_BUILDS` 指定其他构建目录，或设为 `off` 仅构建桌面。虚拟机仍需安装相应的配套运行库。

系统设置由澄屿会话启动，应用使用系统安装的 KDE 设置模块。电源管理依赖 `powerdevil`。切换电源模式还需要 `power-profiles-daemon` 或提供 `org.freedesktop.UPower.PowerProfiles` 的兼容后端，可选档位由后端和硬件决定。构建完成后会检查默认会话的自启动项和运行时依赖，也可以在目标系统运行 `bash scripts/check-power-management.sh` 重新检查。

请在正式澄屿会话或源码验收虚拟机里验证电源管理。嵌套预览的私有会话没有 PowerDevil，设置页会显示电源管理服务不可用。预览终端的 `powerprofilesctl` 仍会连接宿主机的系统总线，请在验收环境执行读写命令。

## 原生扩展

澄屿的控制中心作为 Plasma QML 小组件接入，沿用现有系统服务。澄屿的视觉主题使用 Plasma 自己的主题机制，并在固定的 KWin 版本上验证菜单轮廓、模糊和可选折射。完成核心构建后，再将澄屿版本登记为单独的登录会话，验证输出、锁屏和门户。
