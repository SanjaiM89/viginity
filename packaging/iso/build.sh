#!/usr/bin/env bash
# Builds the Viginity live ISO with live-build. Run as root.
#
# Debian packages are fetched from https://os.lazyconverter.space/debian and
# https://os.lazyconverter.space/debian-security, and the image keeps those
# mirrors configured. The viginity-* packages come from the public archive
# described by the committed config/archives/viginity.list
# (https://os.lazyconverter.space/reef), signed with the key in
# config/archives/viginity.key.
#
# To build against a local (or otherwise alternate, unsigned) APT repository
# without changing the committed archive configuration:
#
#   sudo -n iso/build.sh --repo http://127.0.0.1:8080/debian
#   sudo VIGINITY_REPO_URL=http://127.0.0.1:8080/debian iso/build.sh
#
# With --repo URL (or VIGINITY_REPO_URL) set, the chroot fetches packages from
# URL, suite trixie-nightly (VIGINITY_REPO_SUITE / --suite overrides it),
# component main, with [trusted=yes]. For the duration of the build the
# committed config/archives/viginity.list and viginity.key are moved aside and
# a chroot-only archive list, config/archives/viginity-local.list.chroot, is
# written; live-build removes that list from the chroot before the live
# filesystem is packed and this script deletes it and restores the committed
# files on exit (including after an interrupted build). The image therefore
# ships neither the local URL nor the committed key, and git sees no change to
# config/archives. sudo resets the environment, so pass --repo when invoking
# the script through sudo.
#
# To continue a build whose binary stage failed (for example on a network
# error), pass --resume: the chroot and built filesystem are kept and only
# live-build's binary stage runs again, with the same --repo override active.
#
# Usage: build.sh [--repo URL] [--suite SUITE] [--resume] [NAME]
#   NAME  output name without .iso (default viginity-0.0.1-$ARCH)

set -Eeuo pipefail

if [[ $EUID -ne 0 ]]; then
    echo "This script must be run as root." >&2
    exit 1
fi

cd "$(dirname "$0")"

REPO="${VIGINITY_REPO_URL:-}"
SUITE="${VIGINITY_REPO_SUITE:-trixie-nightly}"
RESUME=false
NAME=""

usage() {
    sed -n '/^# Usage:/,/^#   NAME/p' "$0" | sed 's/^# \{0,1\}//'
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --repo) REPO="${2:?--repo needs a URL}"; shift 2 ;;
        --repo=*) REPO="${1#*=}"; shift ;;
        --suite) SUITE="${2:?--suite needs a suite name}"; shift 2 ;;
        --suite=*) SUITE="${1#*=}"; shift ;;
        --resume) RESUME=true; shift ;;
        -h|--help) usage; exit 0 ;;
        --) shift; break ;;
        -*) echo "Error: unknown option $1" >&2; usage >&2; exit 1 ;;
        *)
            if [[ -n "$NAME" ]]; then
                echo "Error: unexpected argument: $1" >&2
                usage >&2
                exit 1
            fi
            NAME="$1"
            shift
            ;;
    esac
done

if [[ -n "$REPO" ]]; then
    REPO="${REPO%/}"
    case "$REPO" in
        http://*|https://*) ;;
        *) echo "Error: --repo needs an http:// or https:// URL" >&2; exit 1 ;;
    esac
    if [[ -z "$SUITE" || "$SUITE" == *[[:space:]]* ]]; then
        echo "Error: invalid suite name: $SUITE" >&2
        exit 1
    fi
fi

ARCHIVES_DIR=config/archives
LOCAL_LIST="$ARCHIVES_DIR/viginity-local.list.chroot"
BACKUP_DIR="$ARCHIVES_DIR/.build-local-repo-backup"

restore_archives() {
    if [[ -d "$BACKUP_DIR" ]]; then
        for saved in "$BACKUP_DIR"/*; do
            if [[ -e "$saved" ]]; then
                mv "$saved" "$ARCHIVES_DIR/"
            fi
        done
        rmdir "$BACKUP_DIR" 2>/dev/null || true
    fi
}

cleanup() {
    rm -f "$LOCAL_LIST"
    restore_archives
}

# Recover from an interrupted earlier --repo build.
restore_archives

if [[ -n "$REPO" ]]; then
    mkdir -p "$BACKUP_DIR"
    for file in "$ARCHIVES_DIR/viginity.list" "$ARCHIVES_DIR/viginity.key"; do
        if [[ -e "$file" ]]; then
            mv "$file" "$BACKUP_DIR/"
        fi
    done
    cat > "$LOCAL_LIST" <<EOF
# Temporary archive list written by build.sh for --repo; removed after the build.
deb [trusted=yes] $REPO $SUITE main
EOF
    trap cleanup EXIT
    trap 'exit 130' INT TERM HUP
    echo "Using APT repository $REPO ($SUITE main, trusted=yes)" >&2
fi

ARCH="$(dpkg --print-architecture)"
# A BIOS-bootable hybrid image exists only for amd64; arm64 boots UEFI alone.
if [[ "$ARCH" == amd64 ]]; then
    IMAGE=iso-hybrid
    OPTIONS=()
    ISO="live-image-$ARCH.hybrid.iso"
else
    IMAGE=iso
    OPTIONS=(--bootloaders grub-efi)
    ISO="live-image-$ARCH.iso"
fi

if [[ "$RESUME" == true ]]; then
    echo "Resuming the binary stage from the existing build." >&2
    lb binary
else
    lb clean --purge || true

    lb config \
        --mode debian \
        --distribution trixie \
        --architecture "$ARCH" \
        --binary-image "$IMAGE" \
        "${OPTIONS[@]}" \
        --archive-areas "main contrib non-free-firmware" \
        --mirror-bootstrap "https://os.lazyconverter.space/debian/" \
        --mirror-chroot "https://os.lazyconverter.space/debian/" \
        --mirror-binary "https://os.lazyconverter.space/debian/" \
        --mirror-chroot-security "https://os.lazyconverter.space/debian-security/" \
        --mirror-binary-security "https://os.lazyconverter.space/debian-security/" \
        --mirror-debian-installer "https://os.lazyconverter.space/debian/" \
        --parent-mirror-bootstrap "https://os.lazyconverter.space/debian/" \
        --parent-mirror-chroot "https://os.lazyconverter.space/debian/" \
        --parent-mirror-binary "https://os.lazyconverter.space/debian/" \
        --parent-mirror-chroot-security "https://os.lazyconverter.space/debian-security/" \
        --parent-mirror-binary-security "https://os.lazyconverter.space/debian-security/" \
        --parent-mirror-debian-installer "https://os.lazyconverter.space/debian/" \
        --apt-recommends false \
        --debootstrap-options "--include=ca-certificates" \
        --iso-application "Viginity 0.0.1" \
        --iso-preparer "Viginity" \
        --iso-publisher "Viginity" \
        --iso-volume "VIGINITY_0_0_1_$(echo "$ARCH" | tr 'a-z' 'A-Z')" \
        --bootappend-live "boot=live components quiet loglevel=3 splash plymouth.force-scale=1 username=viginity hostname=viginity nouveau.atomic=1"

    lb build
fi

if [[ ! -f "$ISO" ]]; then
    echo "Expected ISO was not produced: $ISO" >&2
    exit 1
fi

NAME="${NAME:-viginity-0.0.1-$ARCH}"
mv "$ISO" "$NAME.iso"
if [[ -f "live-image-$ARCH.packages" ]]; then
    mv "live-image-$ARCH.packages" "$NAME.packages"
fi
