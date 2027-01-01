# packaging

Distribution packaging for the Viginity desktop. The project repositories carry
no packaging of their own; it all lives here.

- `versions` lists each project's upstream version.
- `debian/<project>/debian/` is the `debian/` directory of that project's
  Debian source package.
- `arch/` will hold the Arch Linux PKGBUILDs.
- `iso/` is the live-build configuration of the Debian 13 live ISO.

## Debian

Check out the projects next to this repository, under their repository names:

```
viginity-framework/
viginity-core/
...
packaging/
```

Install the build tools, then build:

```shell
sudo apt install devscripts equivs --no-install-recommends
debian/build.sh --install               # every package, in dependency order
debian/build.sh viginity-core settings  # just these
```

Packages are built in the order of the Build-Depends and Depends in their
control files. With `--install`, each package's build dependencies are
installed first and the package itself afterwards, so the next one can build
against it; without it, those must already be installed.

Each package is built from its checkout's committed HEAD, as a
`3.0 (quilt)` source package with a `.orig.tar.xz` exported by `git archive`.
A `debian/<project>/vendor` file names untracked trees of the checkout that go
into that tarball as well, such as the Skia sources viginity-toolkit's
`scripts/fetch-skia.sh` fetches; a line starting with `!` leaves a path out.
Source and binary packages land in `out/debian/`. With `--snapshot`, each
package is versioned after its checkout's commit, such as
`1.0~git20261020120000.1a2b3c4-1`. The `~` puts snapshots before the release
in `versions`, so it should name the next release, not the last one.

viginity-ghostty-vt, libghostty-vt as a static library that only
viginity-terminal's build uses, has no checkout: it is built from the release
tarballs that `debian/viginity-ghostty-vt/upstream` pins by SHA-256, their
signatures checked with minisign. Its names and paths are its own, so a
distribution's libghostty-vt can be installed beside it. The build needs
`curl`, `minisign` and Zig 0.17 on `PATH`; `debian/viginity-ghostty-vt/fetch-zig.sh`
downloads the pinned Zig and checks it.

`debian/publish.sh trixie-nightly repo/` lays those packages out as the
`trixie-nightly` suite of an APT repository under `repo/`; `--sign` signs it
with the default GnuPG key.

## APT repository

CI builds snapshots each night and on each push here, and publishes them. It
builds only the packages whose commit or packaging changed since the last
publish, along with every package built against one of them, and takes the
rest from the last publish as they are; a change to `versions` or
`debian/build.sh` rebuilds everything:

The repository is served at <https://os.lazyconverter.space/reef> and signed with
the Viginity archive key (`Viginity Archive Signing Key <sanjai@myyahoo.com>`, ed25519,
fingerprint `1C4D 4D1B 20E2 9055 9F4E  276D 6D53 50FF E4E8 446A`):

```
sudo curl -fsSLo /etc/apt/keyrings/viginity.asc https://os.lazyconverter.space/reef/viginity.asc
echo "deb [signed-by=/etc/apt/keyrings/viginity.asc] https://os.lazyconverter.space/reef trixie-nightly main" \
  | sudo tee /etc/apt/sources.list.d/viginity.list
sudo apt update
sudo apt install viginity-desktop
```

## ISO

The ISO installs `viginity-desktop` from os.lazyconverter.space/reef and fetches
Debian packages from os.lazyconverter.space/debian and
os.lazyconverter.space/debian-security. CI builds it for amd64 and arm64 after
each package publish; to build it locally for the machine's architecture, as
root:

```shell
iso/build.sh
```

The live session needs atomic KMS, which the compositor requires. Nouveau
exposes it only when booted with `nouveau.atomic=1`; the ISO adds it to the
kernel command line and installs `/etc/modprobe.d/viginity-nouveau-atomic.conf`,
so installed systems keep it.

## Releasing a version

Change the project's line in `versions` and add a matching entry to its
`debian/changelog` with `dch`.

viginity-release, built with the viginity-desktop metapackage, names the
system Viginity in `/usr/lib/os-release` and takes its version from
viginity-desktop's, so releasing the desktop releases the system. It keeps
Debian's `VERSION_CODENAME`, which changes only when the Debian base moves to
its next release.

## License

Each package's licence is in its `debian/copyright`.
