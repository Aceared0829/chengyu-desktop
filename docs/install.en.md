# Install Chengyu Desktop

[简体中文](install.md) · [Download the latest stable release](https://github.com/ChengYuLinux/chengyu-desktop/releases/latest) · [Release history](https://github.com/ChengYuLinux/chengyu-desktop/releases)

| If you want to… | Start here |
| --- | --- |
| Install Chengyu or try it in a VM | [First install](#first-install) |
| Upgrade an existing Chengyu desktop and runtime suite | [Upgrade an existing suite](#upgrade-an-existing-suite) |
| Install only the desktop package with system-provided dependencies | [Standalone desktop packaging notes (Chinese)](../packaging/arch/README.md) |
| Work on the source | [Build and preview instructions (Chinese)](../README.md#验证) |

## Requirements

Release packages target compatible x86-64 Arch Linux and CachyOS systems. Installation requires administrator access. Check the release notes and package metadata for the required Qt and Plasma versions. You can check your architecture and installed Qt packages with:

```bash
uname -m
pacman -Q qt6-base qt6-declarative qt6-wayland
```

Select the Chengyu Desktop Wayland session from a display manager that supports it, such as SDDM. Users on macOS, Windows, or another Linux distribution can try the packages in a compatible x86-64 Arch guest. The repository's source test launcher expects a locally configured VM disk and build environment.

## Download and verify the release

These steps download the complete suite. For an existing Chengyu suite, follow the [paired upgrade instructions](#upgrade-an-existing-suite) to download the desktop and runtime packages.

In the release's **Assets** section, download the desktop, runtime, and nine app packages, the corresponding `.sig` files, and `SHA256SUMS` into an empty directory. New users also need `chengyu-release.asc`. The **Source code** archives are for browsing or building the source.

If you have GitHub CLI, you can download the same assets this way. To select an older release, pass its tag after `release download`.

```bash
mkdir -p chengyu-download
cd chengyu-download
gh release download --repo ChengYuLinux/chengyu-desktop \
  --pattern '*.pkg.tar.zst' --pattern '*.pkg.tar.zst.sig' \
  --pattern SHA256SUMS --pattern chengyu-release.asc
sha256sum -c SHA256SUMS
```

If you downloaded the files through the browser, run `sha256sum -c SHA256SUMS` in the download directory. Every package and signature should report `OK`.

## First install

You can start in a compatible Arch or CachyOS VM. On a system with KDE/Plasma installed, pacman may ask to replace distribution components that the Chengyu suite provides. Read the transaction before confirming. Keep your existing desktop configuration or a usable VM snapshot if you want to return to it.

Display the fingerprint of the downloaded release key.

```bash
gpg --show-keys --fingerprint ./chengyu-release.asc
```

Compare it with the release page. The current fingerprint is `6AB7 BB65 5F50 8437 C068 AF7E 992F 7F2C BA94 0AD8`. Once it matches, add and locally sign the key.

```bash
sudo pacman-key --add ./chengyu-release.asc &&
  sudo pacman-key --lsign-key 6AB7BB655F508437C068AF7E992F7F2CBA940AD8
```

After trusting the release key, verify the signatures and install all 11 packages from your download directory. See the [standalone packaging notes](../packaging/arch/README.md) if you are using system-provided dependencies.

```bash
(
  sha256sum -c SHA256SUMS || exit 1
  for package in ./chengyu-*.pkg.tar.zst; do
    sudo pacman-key --verify "$package.sig" "$package" || exit 1
  done
) && sudo pacman -U ./chengyu-*.pkg.tar.zst
```

Review the versions and replacements displayed by pacman. If you see an incompatible dependency or a signature error, stop and check your distribution version and downloaded files. Save your work after installing, then select **Chengyu Desktop** at the login screen. Existing user settings stay with your account.

If you started with a command-line-only Arch VM and have no display manager configured, install and enable SDDM. On the next boot, select Chengyu Desktop at the login screen.

```bash
sudo pacman -S --needed sddm &&
  sudo systemctl enable sddm.service
```

## Upgrade an existing suite

From the `v1.1.3` release, download desktop `1.1.3-1`, runtime `6.8.3-20`, their two `.sig` files, and `SHA256SUMS`. Upgrade the desktop and runtime in one transaction to preserve the installed app versions. If your system needs to trust the release key, follow the key import steps under [First install](#first-install).

```bash
(
  desktop_package=./chengyu-desktop-1.1.3-1-x86_64.pkg.tar.zst
  runtime_package=./chengyu-runtime-6.8.3-20-x86_64.pkg.tar.zst
  sha256sum -c --ignore-missing SHA256SUMS || exit 1
  for package in "$desktop_package" "$runtime_package"; do
    sudo pacman-key --verify "$package.sig" "$package" || exit 1
  done
  sudo pacman -U "$desktop_package" "$runtime_package"
)
```

Review the package versions and dependencies shown by pacman. Save your work after the upgrade, then log in to the **Chengyu Desktop** Wayland session again.

## Check the installation and get help

To check the complete suite, run:

```bash
pacman -Q chengyu-desktop chengyu-runtime
pacman -Dk
```

When asking for help, include your distribution, architecture, Chengyu and Qt versions, and whether this was a first install or an upgrade. Include the pacman output or reproduction steps where relevant. [Report an issue](https://github.com/ChengYuLinux/chengyu-desktop/issues)
