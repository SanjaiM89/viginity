# Viginity

Viginity is a Linux distribution built on Debian (`amd64` and `arm64`) for people at home on a Mac. Its desktop is written from scratch in C++ and Skia, from the Wayland compositor to the built-in apps.

[Website](https://viginity.lazyconverter.space) · [Download](https://viginity.lazyconverter.space/) · [Documentation](https://viginity.lazyconverter.space/docs) · [News](https://viginity.lazyconverter.space/news) · [Discord](https://discord.gg/mhUVu4dPH8) · [X](https://x.com/viginityos) · [Sponsor](https://github.com/sponsors/viginityos)

## Highlights

- **Wayland compositor and shell** — `viginity-compositor` handles window management, effects and animations, and draws the menu bar, Dock, launcher and lock screen directly. `viginity-dm` manages login and starts the session.
- **Native C++ and Skia toolkit** — `viginity-toolkit` is a lightweight native UI toolkit shared by the desktop and every built-in app: Files, Settings, Terminal, Text Editor, Preview, Video Player, Calendar, Calculator, Clock, Disk Utility and System Monitor.
- **Compositor-level agent control** — With [`viginity-computer-use`](https://github.com/SanjaiM89/viginity), MCP-compatible agents such as Claude Code and Codex can see the screen, click and type through the compositor itself. Viginity asks permission first, keeps a Stop button in the menu bar while an agent is active, and pauses the moment you touch the pointer or keyboard.

## Getting Viginity

- **ISO images (`amd64` & `arm64`)**: Download from [viginity.lazyconverter.space](https://viginity.lazyconverter.space/).
- **Build from source**: Follow [docs/building.md](docs/building.md) to build and install the Viginity desktop on an existing Linux distribution.

## Documentation

The documentation lives in [`docs/`](docs/README.md) and is published at [viginity.lazyconverter.space/docs](https://viginity.lazyconverter.space/docs).

## Feedback & Contributing

The [contribution guide](CONTRIBUTING.md) explains Viginity's design philosophy and when to propose a new setting.

- **Source code**: All public repositories live under [github.com/SanjaiM89/viginity](https://github.com/SanjaiM89/viginity).
- **Official sources**: Viginity is published only through [viginity.lazyconverter.space](https://viginity.lazyconverter.space), [github.com/SanjaiM89/viginity](https://github.com/SanjaiM89/viginity), [viginity.lazyconverter.space](https://viginity.lazyconverter.space/) and [@viginityos](https://x.com/viginityos) on X. Any other website, repository or account using the Viginity or ViginityOS name is not run by this project.
- **Issues & feedback**: Open an issue in this repository for general questions, feedback or cross-component bugs, or in the specific component repository.
- **Translations**: See [docs/translating.md](docs/translating.md).
- **Support the project**: [GitHub Sponsors](https://github.com/sponsors/viginityos).

## License

This repository is licensed under the [BSD-3-Clause License](LICENSE). Individual component repositories may use their own licenses; see each repository's `LICENSE` file for details.
