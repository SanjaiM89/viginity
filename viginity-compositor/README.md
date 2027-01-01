# Viginity Compositor

The Viginity Wayland compositor, with window management, the desktop shell,
the lock screen and Xwayland in one process. Its Wayland server and window
management are designed after Chromium's Exo and Ash.

<img src="screenshots/desktop.jpg" alt="Viginity desktop" width="1080">

## Dependencies

viginity-toolkit, the viginity-framework clients and libwayland 1.23 or newer.
At runtime it needs `adwaita-icon-theme` and `xwayland`. Tests also need
`libgtest-dev`.

## Build

```bash
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
sudo make install
```

Pass `-DBUILD_TESTING=ON` to build the tests.

## Dynamic swap

The package also installs `viginity-swapd`, a small system service that keeps
disk swap behind zram. zram stays first choice at priority 100; when free swap
falls below 2 GiB the daemon adds an 8 GiB swapfile at priority 10, and it
reclaims an almost empty file once memory is comfortable again. It stops
before the root filesystem would drop below 20 GiB free.

The daemon is deliberately separate from the compositor: the compositor runs
as the logged-in user, while swap is global and must work before any graphical
session exists. Settings live in `/etc/viginity/swapd.conf`; run
`viginity-swapd --status` to see the current pool and the next action.

## Open-source references

Parts of the compositor were written with an open-source project as their
reference:

- `src/input/pointer_acceleration.cpp`: pointer acceleration curves,
  reimplemented from [IOHIDFamily](https://github.com/apple-oss-distributions/IOHIDFamily)
  (Apple Public Source License 2.0): `IOHIDParametricAcceleration`'s
  parametric curve. Its curve table is the `HIDAccelCurves` table of
  IOHIDFamily's generic HID pointer, converted from 16.16 fixed point, so
  the file is under the APSL 2.0; see [LICENSE.apsl](LICENSE.apsl).

## License

BSD-3-Clause; see [LICENSE](LICENSE). Files that follow Chromium's code keep
its notice in [LICENSE.chromium](LICENSE.chromium), code from sommelier
in [LICENSE.sommelier](LICENSE.sommelier), and
`src/input/pointer_acceleration.cpp` is under the APSL 2.0
([LICENSE.apsl](LICENSE.apsl)).
