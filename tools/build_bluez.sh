#!/bin/sh
# Rebuild Debian's bluez with patches/bluez/*.patch (docker rootfsbuild, arm64 trixie). Output: scratch/bluez/*.deb
# 0001: upstream a338533f913b -- bluetoothd SIGSEGV in discovery_op_complete() when a GATT discovery is cut short
#       and redone (Flydigi APEX 5 in BLE mode hides its HID service until the link is encrypted).
set -e
cd "$(dirname "$0")/.."
docker exec rootfsbuild rm -rf /root/bluez-build
docker exec rootfsbuild mkdir -p /root/bluez-build/patches
for p in patches/bluez/*.patch; do docker cp "$p" rootfsbuild:/root/bluez-build/patches/; done
docker exec rootfsbuild sh -ec '
  export DEBIAN_FRONTEND=noninteractive
  [ -f /etc/apt/sources.list.d/src.sources ] || printf "Types: deb-src\nURIs: http://deb.debian.org/debian\nSuites: trixie\nComponents: main\nSigned-By: /usr/share/keyrings/debian-archive-keyring.pgp\n" > /etc/apt/sources.list.d/src.sources
  apt-get update -qq
  apt-get install -y -qq dpkg-dev devscripts quilt >/dev/null
  apt-get build-dep -y -qq bluez >/dev/null
  cd /root/bluez-build && apt-get source -qq bluez >/dev/null
  cd bluez-5.*/
  for p in ../patches/*.patch; do n=opd-$(basename $p); cp $p debian/patches/$n; echo $n >> debian/patches/series; done
  QUILT_PATCHES=debian/patches quilt push -a -q >/dev/null
  DEBFULLNAME=opd2407 DEBEMAIL=opd2407@localhost dch -l +opd "Add upstream gatt-client double-queued service fix." >/dev/null
  dpkg-buildpackage -b -uc -us -j$(nproc) > ../build.log 2>&1 || { tail -30 ../build.log; exit 1; }
  ls ../*.deb'
mkdir -p scratch/bluez; rm -f scratch/bluez/*.deb
for f in $(docker exec rootfsbuild sh -c 'ls /root/bluez-build/*.deb'); do docker cp rootfsbuild:$f scratch/bluez/; done
ls scratch/bluez
