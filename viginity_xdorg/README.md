# xdg-desktop-portal for Viginity

This is a downstream packaging tree of
[xdg-desktop-portal](https://github.com/flatpak/xdg-desktop-portal) 1.20.3 for
Viginity. It adds one patch on top of Debian's `1.20.3+ds-1` source:

**`debian/patches/viginity-ask-for-an-activation-token.patch`**

When an application opens a URI through `org.freedesktop.portal.OpenURI`
without an `activation_token`, the portal asks the Viginity compositor for one
through `org.viginity.Activation1.CreateToken` and launches the browser with
it. Chat clients and web apps (for example ZapFast and Telegram) do not send a
token, so the browser window that opened was not brought forward and did not
switch desks.

## Requirements

* `viginity-compositor` with `org.viginity.Activation1` (commit `12ce605` or
  later).
* The portal must run as `/usr/libexec/xdg-desktop-portal`. The compositor
  accepts `CreateToken` only from that executable, which must be root-owned
  and not writable by group or other.
* A session bus.

## Build

```sh
sudo apt-get build-dep xdg-desktop-portal
DEB_BUILD_OPTIONS="nocheck nodoc" dpkg-buildpackage -b -us -uc
```

The resulting package is `xdg-desktop-portal_1.20.3+ds-1sanjaim1_amd64.deb`.
`dpkg-buildpackage -d` skips the build-dependency check when they are known to
be present.

## Install

```sh
sudo apt install ./xdg-desktop-portal_1.20.3+ds-1sanjaim1_amd64.deb
systemctl --user restart xdg-desktop-portal.service
```

The compositor must be restarted (log out and back in) so that it starts
offering the activation service.

## Verify

```sh
./tools/verify-activation-link.sh
```

The script checks that a normal process is refused, switches to another desk,
opens a link through the portal, and reports whether the existing Brave
window became active.

## Upstream status

This is a desktop-specific bridge, not a change to the portal API. Upstream
1.20.3 has no standard way for the portal to mint an activation token; the
caller is expected to supply one. The fix belongs in the compositor's
activation-token service and in this packaging until such a mechanism exists.

---

[![Portals](doc/website/assets/readme.png)](https://flatpak.github.io/xdg-desktop-portal/)

# [XDG Desktop Portal](https://flatpak.github.io/xdg-desktop-portal/)

A portal frontend service for [Flatpak](https://flatpak.org) and other
desktop containment frameworks.

xdg-desktop-portal works by exposing a series of D-Bus interfaces known as
_portals_ under a well-known name (`org.freedesktop.portal.Desktop`) and object
path (`/org/freedesktop/portal/desktop`).

The portal interfaces include APIs for file access, opening URIs, printing
and others.

Documentation about the Common Conventions, as well as documentation for
App Developers, Desktop Developers and Contributors can be found
[here](https://flatpak.github.io/xdg-desktop-portal/docs/).


