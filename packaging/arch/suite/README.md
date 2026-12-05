# 澄屿运行库与应用套件

套件包含桌面、运行库和九个澄屿应用包。本版的 `chengyu-runtime 6.8.3-20` 依赖 `chengyu-desktop 1.1.3-1`。运行库使用锁定版本的 Arch 签名包作为构建输入。九个应用包沿用 1.1.0 稳定版的产物，保留对应上游包的许可证、资源和系统集成数据。各包沿用二进制、插件和桌面文件的系统路径，供现有应用调用。

pacman 在同一次事务中用等价的包版本替换被套件接管的发行版包。套件仍使用系统提供的 Qt、图形驱动、音频服务和其他通用依赖。后续更新运行库时，需要更新锁定清单、重新生成包并复验桌面会话。完整构建来源记录在 `/usr/share/chengyu/suite/`。

已安装澄屿套件的用户，在同一笔事务中升级桌面和运行库即可。单独升级过应用的用户也可以保留已安装的应用版本。

## 首次安装和验证

[下载与安装指南](../../../docs/install.md)包括浏览器下载、首次信任发行密钥、用虚拟机试用和已有套件升级。

在兼容的 x86-64 Arch/CachyOS 虚拟机中解开测试套件。已安装首版至第三版澄屿 Beta 的环境通常已经信任澄屿发行密钥。初次使用的环境应核对公钥指纹 `6AB7 BB65 5F50 8437 C068 AF7E 992F 7F2C BA94 0AD8`，再导入并本地签名。

```bash
(
    sha256sum -c SHA256SUMS || exit 1
    for package in chengyu-*.pkg.tar.zst; do
        sudo pacman-key --verify "$package.sig" "$package" || exit 1
    done
) && sudo pacman -U ./chengyu-*.pkg.tar.zst
```

升级时逐项确认 pacman 显示的替换列表。安装完成后，以新的澄屿 Wayland 会话登录，检查文件管理器、终端、系统设置、锁屏和电源服务。新装系统还需要配置登录管理器。

## 升级已有套件

在解开的发布套件目录中检查校验值并验证两个升级包的签名，然后一并安装。

```bash
(
    sha256sum -c SHA256SUMS || exit 1
    for package in chengyu-desktop-1.1.3-1-x86_64.pkg.tar.zst chengyu-runtime-6.8.3-20-x86_64.pkg.tar.zst; do
        sudo pacman-key --verify "$package.sig" "$package" || exit 1
    done
) && sudo pacman -U ./chengyu-desktop-1.1.3-1-x86_64.pkg.tar.zst ./chengyu-runtime-6.8.3-20-x86_64.pkg.tar.zst
```

## 重新打包

`packages.lock.json` 固定了 Arch 输入包的名称、版本、校验值，以及各应用对应的 ChengYuLinux 源码提交。准备清单中所有原始 `.pkg.tar.zst` 及同名 `.sig` 文件，可以使用已有的 pacman 缓存或归档中的对应版本。

```bash
mkdir -p inputs
jq -r '.runtime[], .applications[] | [.name,.filename] | @tsv' packaging/arch/suite/packages.lock.json |
while IFS=$'\t' read -r name archive; do
    base="https://archive.archlinux.org/packages/${name:0:1}/$name"
    curl -fL "$base/$archive" -o "inputs/$archive" &&
        curl -fL "$base/$archive.sig" -o "inputs/$archive.sig" || exit 1
done
```

分别在锁定提交上构建每个应用。使用 Qt 6.12.1、KF6 与 Plasma 6.8.3 开发环境，将应用安装至独立的暂存目录。以 `dolphin` 为例。

```bash
apps="$HOME/Projects/ChengYuLinux"
cmake -S "$apps/chengyu-dolphin" -B build/dolphin -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DKDE_INSTALL_USE_QT_SYS_PATHS=ON -DKDE_INSTALL_SYSCONFDIR=/etc \
    -DKDE_INSTALL_LIBEXECDIR=lib -DCMAKE_SKIP_INSTALL_RPATH=ON \
    -DBUILD_TESTING=OFF
cmake --build build/dolphin
DESTDIR="$PWD/stages/dolphin" cmake --install build/dolphin
```

Okular 需要 `kdegraphics-mobipocket` 的开发文件来构建 Mobipocket 插件。没有 `kdoctools` 时，可用 `-DFORCE_NOT_REQUIRED_DEPENDENCIES=KF6DocTools` 省略离线手册。使用优化版 CachyOS glibc 构建时，用 `-DCMAKE_EXE_LINKER_FLAGS=-B<Arch glibc 启动对象目录>/` 指向同版本的通用 x86-64 glibc 启动对象。

使用普通用户运行打包工具。它会复核 Arch 包签名和哈希、应用源码提交、重建的二进制和文件归属，再调用 makepkg。

```bash
python3 packaging/arch/suite/build.py \
    --inputs inputs --stages stages --apps /path/to/ChengYuLinux \
    --output build/standalone-suite/release
```
