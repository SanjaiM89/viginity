# Computer Use

An MCP server that lets agent apps see the Viginity desktop and use its
pointer and keyboard, once the user allows it. It speaks MCP over stdio and
drives viginity-compositor's `viginity_computer_control_v1` and
`ext_image_copy_capture`; the compositor asks the user for consent and can
stop the agent at any time.

## Dependencies

CMake, a C++20 compiler, Viginity Toolkit (`Viginity::ToolkitBase`), and:

```shell
sudo apt install cmake pkg-config libwayland-dev libwayland-bin \
  wayland-protocols libpng-dev libjpeg-dev libicu-dev
```

For the unit tests (`-DBUILD_TESTING=ON`), install `libgtest-dev`.

## Build

```shell
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Install

```shell
sudo cmake --install build
```

The compositor only trusts the server at `/usr/bin/viginity-computer-use`.

## Use

Add it to an agent app as a stdio MCP server, for example:

```shell
claude mcp add viginity -- /usr/bin/viginity-computer-use
```

## License

BSD-3-Clause; see [LICENSE](LICENSE).
