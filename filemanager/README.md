# File Manager

Viginity File Manager, simple to use, beautiful, and retain the classic PC interactive design.

<img src="screenshots/filemanager.png" alt="File Manager" width="945">

## Dependencies

File Manager is built on [viginity-toolkit](https://github.com/SanjaiM89/viginity) and
the files library of [viginity-framework](https://github.com/SanjaiM89/viginity);
install them first. The mount service needs FUSE, libssh, libsmbclient, libmtp and
libudev, and zlib, bzip2, liblzma and LZFSE for disk images; archives need libarchive
and libzip. Image drops use libcurl. GoogleTest for the tests.

Debian/Ubuntu:

```shell
sudo apt install build-essential cmake pkg-config libicu-dev libarchive-dev libzip-dev \
    libfuse3-dev libssh-dev libsmbclient-dev libmtp-dev libudev-dev zlib1g-dev libbz2-dev \
    liblzma-dev liblzfse-dev libgtest-dev libcurl4-openssl-dev
```

Formatting a volume from the sidebar's Format... menu needs the mkfs program
of each file system it offers (dosfstools, exfatprogs, ntfs-3g, e2fsprogs,
xfsprogs, btrfs-progs). UDisks2 is asked first, so a file system whose mkfs
is missing is simply not offered.

## Build

```shell
cmake -S . -B build -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

## Tests

```shell
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

## License

BSD-3-Clause; see [LICENSE](LICENSE).
