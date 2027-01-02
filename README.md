<img src="branding/viginity-lockup.svg" alt="Viginity" width="384">

# Viginity

**Viginity** is an open-source operating system: Linux as the kernel, Debian as the package base, and its own desktop on top.

**What's new?** Nothing new, honestly. It's a hobby project. Viginity is its own desktop — its own Wayland compositor, toolkit, framework and apps — with a lot of customization on top. I use it as my primary operating system on my own laptop, so it is the desktop I actually work on, break and fix every day.

- Website: <https://viginity.lazyconverter.space>
- Source: <https://github.com/SanjaiM89/viginity>

## What is in this repository

Everything lives in one repository: the desktop, the apps, the themes, the Debian packaging and the live ISO configuration.

| Folder | What it is |
|---|---|
| `viginity-toolkit` | the UI toolkit: Wayland client widgets drawn with Skia |
| `viginity-framework` | shared system APIs and D-Bus clients (display, audio, network, power, accounts, appearance, …) |
| `viginity-core` | the session, its system services and helpers |
| `viginity-compositor` | the Wayland compositor: window management, the shell, the lock screen |
| `viginity-dm` | the display manager (login greeter) |
| `viginity-installer` | the installer, which copies the live system onto a disk |
| `viginity-webkit` | the web engine (a WebKit port based on WPE WebKit) |
| `viginity-computer-use` | MCP server that lets agent apps see and use the desktop, with permission |
| `viginity` | the distribution repository: docs and design rules |
| `viginity-dynamic-island` | the dynamic island shell component |
| `viginity_xdorg` | packaging of xdg-desktop-portal 1.20.3 for Viginity |
| `xdg-desktop-portal-viginity` | the xdg-desktop-portal backend |
| `qt-plugins` | Qt platform theme: dark mode, system fonts and icons, file chooser |
| `settings` | System Settings |
| `filemanager` | the file manager |
| `terminal`, `text-editor`, `video-player`, `preview`, `clock`, `calendar`, `calculator`, `disk-utility`, `system-monitor`, `screenshot`, `viginity-spotlight` | desktop apps |
| `icons`, `looks`, `wallpapers`, `plymouth-theme` | themes, icons and other artwork |
| `packaging` | Debian packaging for every project (`debian/`), the APT repository publisher and the `live-build` configuration of the live ISO (`iso/`) |

## Screenshots

Fresh boot of the 0.0.1 live ISO in QEMU:

| | |
|---|---|
| ![Fresh boot of the 0.0.1 ISO (BIOS)](docs/screenshots/desktop.jpg) | ![The installer's welcome page (UEFI)](docs/screenshots/installer.jpg) |
| Fresh boot of the 0.0.1 ISO in QEMU (BIOS) | `viginity-installer`'s welcome page (UEFI) |
| ![Spotlight searching for Terminal](docs/screenshots/spotlight.jpg) | ![The Dynamic Island notification pill expanded](docs/screenshots/dynamic-island.jpg) |
| Spotlight, opened with a tap of Command (Super in the PC convention) | The Dynamic Island notification pill expanded |
| ![The calendar and live clock popup](docs/screenshots/calendar.jpg) | ![The top bar revealed over a fullscreen terminal](docs/screenshots/fullscreen.jpg) |
| The clock's calendar and live clock popup | The top bar revealed at the top edge in fullscreen |
| ![fastfetch in the terminal (UEFI)](docs/screenshots/fastfetch.jpg) | ![Settings About (UEFI)](docs/screenshots/settings-about.jpg) |
| `fastfetch` in viginity-terminal (UEFI) | Settings → About (UEFI) |
| ![Fresh boot of the 0.0.1 ISO (BIOS), with the installer](docs/screenshots/desktop-bios.jpg) | ![BIOS boot menu](docs/screenshots/bios-menu.png) |
| Fresh boot of the 0.0.1 ISO in QEMU (BIOS), with the installer welcome page | BIOS boot menu |
| ![GRUB menu (UEFI)](docs/screenshots/grub-menu.png) | ![Boot splash (BIOS)](docs/screenshots/boot-splash.png) |
| GRUB menu of the ISO (UEFI) | Plymouth boot splash (BIOS) |

## Building

The system is built from Debian 13 (trixie) packages plus a live ISO:

- **Packages** — `packaging/debian/build.sh` builds the `.deb` packages in dependency order from the project checkouts, and `packaging/debian/publish.sh` lays them out as an APT repository. See `packaging/README.md` for the details and the dependency list.
- **ISO** — `packaging/iso/build.sh` runs `live-build` (as root) and produces the hybrid BIOS/UEFI image for amd64 (and a UEFI image for arm64). The ISO installs `viginity-desktop` from the APT repository and ships `viginity-installer`.

The desktop needs atomic KMS; on nouveau the ISO adds `nouveau.atomic=1` to the kernel command line and keeps it on installed systems.

## Status

Hobby project, early days. The desktop works as my daily driver; expect rough edges and the occasional broken update. Bug reports and patches are welcome on GitHub.

## License

Each package's license is in its `packaging/debian/<project>/debian/copyright`; the top-level LICENSE files in the source folders cover the rest.
