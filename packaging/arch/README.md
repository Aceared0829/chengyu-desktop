# 澄屿桌面 1.0.0 Beta

该预览版以 `82dab080` 为源码基线。`main` 继续用于日常开发。Beta 仍有不完善的地方，适合在测试机器或虚拟机上试用。正式发布前还需要覆盖不同显卡与缩放比例、玻璃和文字可读性、电源管理以及从其他会话切换等场景。

Arch 包版本是 `1.0.0beta-1`，架构为 `x86_64`。这次构建使用 Plasma/KWin 6.8.3 和 Qt 6.12.1。包会检查这些 ABI 依赖。如果系统更新需要替换这组版本，先卸载 Beta，再完成系统升级。CachyOS 壁纸与 WhiteSur 指针主题均可选。

## 安装单个包

```bash
base=https://github.com/Aceared0829/chengyu-desktop/releases/download/v1.0.0-beta
pkg=chengyu-desktop-1.0.0beta-1-x86_64.pkg.tar.zst
curl -fLO "$base/chengyu-beta.asc"
curl -fLO "$base/$pkg"
curl -fLO "$base/$pkg.sig"
gpg --show-keys --fingerprint chengyu-beta.asc
```

确认签名密钥指纹为 `6AB7 BB65 5F50 8437 C068 AF7E 992F 7F2C BA94 0AD8`，然后导入密钥并安装。

```bash
sudo pacman-key --add chengyu-beta.asc
fingerprint=$(gpg --show-keys --with-colons chengyu-beta.asc | awk -F: '$1 == "fpr" {print $10; exit}')
sudo pacman-key --lsign-key "$fingerprint"
sudo pacman -U "./$pkg"
```

退出当前会话后，在登录器中选择「澄屿桌面 1.0 Beta」。包将程序放在 `/opt/chengyu-desktop` 并注册独立的 Wayland 会话。卸载命令是 `sudo pacman -R chengyu-desktop`。

## 通过 pacman 软件源安装

完成签名密钥确认和导入后，将 `[chengyu-beta]` 段添加到 `/etc/pacman.conf`。配置文件随 Release 提供。 [chengyu-beta.conf](https://github.com/Aceared0829/chengyu-desktop/releases/download/v1.0.0-beta/chengyu-beta.conf)

```bash
sudo pacman -Syu chengyu-beta/chengyu-desktop
```

这是项目自己的签名软件源，固定指向该 Beta 的 Release。Arch Linux 和 CachyOS 的官方仓库由各自项目维护。

## 重新构建

从 GitHub Release 下载 `PKGBUILD` 和 `chengyu-desktop-source-82dab080.tar.gz`，放在同一个目录。在兼容的 Arch/CachyOS 构建环境中以普通用户运行 `makepkg -s`。可用 `CHENGYU_JOBS` 设置并行数。

如果构建主机使用优化版 glibc，将 `CHENGYU_GLIBC_CRT_DIR` 设为同版本、由 Arch Linux 签名的通用 `x86_64` glibc 启动对象所在目录，或在标准 Arch 构建环境运行 `makepkg`。
