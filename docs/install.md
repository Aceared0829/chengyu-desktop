# 安装澄屿桌面

[English](install.en.md) · [下载最新稳定版](https://github.com/ChengYuLinux/chengyu-desktop/releases/latest) · [版本历史](https://github.com/ChengYuLinux/chengyu-desktop/releases)

| 使用场景 | 入口 |
| --- | --- |
| 第一次用澄屿，或在虚拟机里体验 | [首次安装](#首次安装) |
| 已安装澄屿桌面和运行库套件 | [升级已有套件](#升级已有套件) |
| 只准备安装桌面包，运行库由系统提供 | [独立桌面包](../packaging/arch/README.md) |
| 打算开发或查看源码 | [构建与预览](../README.md#验证) |

## 系统要求

发行包适用于兼容的 x86-64 Arch Linux / CachyOS，安装需要管理员权限。发布页和包元数据列出了对应的 Qt、Plasma 依赖。先用以下命令查看机器架构和已安装的版本。Wayland 会话可以从 SDDM 等支持 Wayland 会话的登录管理器进入。

```bash
uname -m
pacman -Q qt6-base qt6-declarative qt6-wayland
```

其他 Linux 发行版、Windows 和 macOS 的用户可以用 x86-64 Arch 虚拟机按照同一份指南试用。源码验收脚本需要预先配置本地虚拟磁盘和构建环境。

## 下载并核对发布包

以下步骤用于下载完整套件。已有澄屿套件的用户可按[升级步骤](#升级已有套件)下载桌面和运行库。

1. 打开稳定版 Release 的 **Assets**。把同一版本的桌面、运行库、九款配套应用、每个包对应的 `.sig` 以及 `SHA256SUMS` 下载到一个空目录。首次安装还需要 `chengyu-release.asc`。页面的 **Source code** 压缩包用于查看源码。
2. 命令行用户也可以使用 GitHub CLI，把这些文件下载到新目录。若下载较旧版本，在 `release download` 后加上相应标签，例如 `v1.0.1`。

```bash
mkdir -p chengyu-download
cd chengyu-download
gh release download --repo ChengYuLinux/chengyu-desktop \
  --pattern '*.pkg.tar.zst' --pattern '*.pkg.tar.zst.sig' \
  --pattern SHA256SUMS --pattern chengyu-release.asc
```

在下载目录中运行哈希校验。所有包和签名应显示 `OK`。

```bash
sha256sum -c SHA256SUMS
```

## 首次安装

第一次体验时可以在兼容的 Arch/CachyOS 虚拟机里操作。对于已有 KDE/Plasma 的机器，pacman 可能会询问是否替换桌面和套件所提供的发行版组件。安装前检查事务，确认是你准备迁移的系统，并保留已有桌面配置或可恢复的虚拟机快照。

首次信任澄屿发行密钥时，查看下载的公钥指纹。

```bash
gpg --show-keys --fingerprint ./chengyu-release.asc
```

确认指纹与发布页一致。当前发行密钥指纹为 `6AB7 BB65 5F50 8437 C068 AF7E 992F 7F2C BA94 0AD8`。核对后导入并本地签名。

```bash
sudo pacman-key --add ./chengyu-release.asc &&
  sudo pacman-key --lsign-key 6AB7BB655F508437C068AF7E992F7F2CBA940AD8
```

信任发行密钥后，在下载目录中验证签名并安装完整套件的 11 个包。[独立桌面包说明](../packaging/arch/README.md)列出了使用系统提供的依赖时的安装方法。

```bash
(
  sha256sum -c SHA256SUMS || exit 1
  for package in ./chengyu-*.pkg.tar.zst; do
    sudo pacman-key --verify "$package.sig" "$package" || exit 1
  done
) && sudo pacman -U ./chengyu-*.pkg.tar.zst
```

检查 pacman 显示的版本和替换列表。遇到依赖版本不兼容或签名错误时先停止事务，核对系统版本和下载目录中的文件。装完后保存现有会话的工作，从登录页选择 **Chengyu Desktop** Wayland 会话。已有的澄屿主题和用户配置会继续随你的账号加载。

如果你从只有命令行的 Arch 虚拟机开始，而且还没有配置登录管理器，可以安装 SDDM 并让它随系统启动。下次开机后在登录页选择澄屿会话。

```bash
sudo pacman -S --needed sddm &&
  sudo systemctl enable sddm.service
```

## 升级已有套件

在 `v1.1.4` 的发布页下载桌面 `1.1.4-1`、运行库 `6.8.3-21`、两个对应的 `.sig` 文件和 `SHA256SUMS`。用同一笔事务升级桌面和运行库，保留已安装的应用版本。若系统尚未信任发行密钥，请先按[首次安装](#首次安装)中的步骤导入密钥。

```bash
(
  desktop_package=./chengyu-desktop-1.1.4-1-x86_64.pkg.tar.zst
  runtime_package=./chengyu-runtime-6.8.3-21-x86_64.pkg.tar.zst
  sha256sum -c --ignore-missing SHA256SUMS || exit 1
  for package in "$desktop_package" "$runtime_package"; do
    sudo pacman-key --verify "$package.sig" "$package" || exit 1
  done
  sudo pacman -U "$desktop_package" "$runtime_package"
)
```

检查 pacman 显示的版本和依赖。升级完成后保存工作，再重新登录 **Chengyu Desktop** Wayland 会话。

## 安装后检查与求助

完整套件的检查命令如下。

```bash
pacman -Q chengyu-desktop chengyu-runtime
pacman -Dk
```

需要帮助时，附上发行版、架构、澄屿和 Qt 版本，以及你选的是首次安装还是升级。根据问题补充 pacman 输出或复现步骤。 [提交问题](https://github.com/ChengYuLinux/chengyu-desktop/issues)
