#!/bin/bash
# Build gamescope 3.17.1 for the tablet into /opt/gamescope and pack it as scratch/gamescope/gamescope.tgz +
# rootfs/gamescope.tgz (on a running tablet: tar -C / -xzf gamescope.tgz).
#
# Used nested on Xorg by /usr/local/bin/opd-game (per-game resolution + FSR, Steam Deck style). gamescope's bundled
# wlroots 0.20 needs newer libs than trixie has, so wayland 1.24, libdrm 2.4.129, xkbcommon 1.8.1, pixman 0.46 and
# wayland-protocols 1.47 are built into /opt/gamescope too (rpath /opt/gamescope/lib); Vulkan-Headers 1.4.335 are
# only needed at build time. patches/gamescope/*.patch go on top (PanVK-kbase has no DRM node).
# MangoHud 0.8.4 (mangoapp = SteamOS' performance overlay, gamescope --mangoapp) goes into the same prefix with
# patches/mangohud/*.patch (Mali kbase GPU stats from GED, MediaTek sensors); config /etc/MangoHud.conf.
# Runtime packages on the tablet: libsdl2-2.0-0 libseat1 libxcb-errors0 libeis1 libluajit-5.1-2 xwayland libglfw3.
# Builds in the arm64 debian:trixie container "mesabuild" (tools/build_mesa.sh creates it).
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
C=mesabuild
docker inspect $C >/dev/null 2>&1 || { echo "container $C missing: run tools/build_mesa.sh first" >&2; exit 1; }
docker start $C >/dev/null
docker exec $C rm -rf /work/gs-patches /work/mh-patches
docker cp "$P/patches/gamescope" $C:/work/gs-patches
docker cp "$P/patches/mangohud" $C:/work/mh-patches
docker exec $C bash -euo pipefail -c '
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends cmake meson ninja-build pkg-config git \
  ca-certificates g++ glslang-tools bison hwdata libbenchmark-dev libcap-dev libdecor-0-dev libeis-dev libinput-dev \
  libluajit-5.1-dev libpipewire-0.3-dev libsdl2-dev libseat-dev libstb-dev libglm-dev libudev-dev libx11-dev \
  libx11-xcb-dev libxcb1-dev libxcb-composite0-dev libxcb-dri3-dev libxcb-errors-dev libxcb-ewmh-dev \
  libxcb-icccm4-dev libxcb-present-dev libxcb-render-util0-dev libxcb-res0-dev libxcb-shm0-dev libxcb-xfixes0-dev \
  libxcb-xinput-dev libxcb-xkb-dev libxcomposite-dev libxcursor-dev libxdamage-dev libxext-dev libxfixes-dev \
  libxi-dev libxkbcommon-dev libxmu-dev libxrender-dev libxres-dev libxtst-dev libxxf86vm-dev liblcms2-dev \
  libvulkan-dev libexpat1-dev libffi-dev libxml2-dev libdisplay-info-dev xwayland \
  libglfw3-dev libgl-dev libdbus-1-dev nlohmann-json3-dev python3-mako > /dev/null
mkdir -p /work/gs && cd /work/gs
src() { [ -d "$1" ] || git clone -q --depth 1 --recurse-submodules -b "$2" "$3" "$1" 2>/dev/null; }
src Vulkan-Headers v1.4.335 https://github.com/KhronosGroup/Vulkan-Headers.git
src wayland 1.24.0 https://gitlab.freedesktop.org/wayland/wayland.git
src drm libdrm-2.4.129 https://gitlab.freedesktop.org/mesa/drm.git
src libxkbcommon xkbcommon-1.8.1 https://github.com/xkbcommon/libxkbcommon.git
src wayland-protocols 1.47 https://gitlab.freedesktop.org/wayland/wayland-protocols.git
src pixman pixman-0.46.4 https://gitlab.freedesktop.org/pixman/pixman.git
src gamescope 3.17.1 https://github.com/ValveSoftware/gamescope.git
src MangoHud v0.8.4 https://github.com/flightlessmango/MangoHud.git
rm -rf /opt/gamescope
export PKG_CONFIG_PATH=/opt/gamescope/lib/pkgconfig:/opt/gamescope/share/pkgconfig PATH=/opt/gamescope/bin:$PATH
cmake -S Vulkan-Headers -B Vulkan-Headers/build -DCMAKE_INSTALL_PREFIX=/usr/local > /dev/null && cmake --install Vulkan-Headers/build > /dev/null
m() { d=$1; shift; rm -rf $d/build; meson setup $d/build $d --prefix=/opt/gamescope --libdir=lib --buildtype=release "$@" > /dev/null
      ninja -C $d/build install > /dev/null; echo "built $d"; }
m wayland -Dtests=false -Ddocumentation=false -Ddtd_validation=false
m drm -Dtests=false -Dman-pages=disabled -Dintel=disabled -Dradeon=disabled -Damdgpu=disabled -Dnouveau=disabled \
  -Dvmwgfx=disabled -Dfreedreno=disabled -Dvc4=disabled -Detnaviv=disabled -Dexynos=disabled -Domap=disabled \
  -Dtegra=disabled -Dcairo-tests=disabled -Dvalgrind=disabled
m libxkbcommon -Denable-docs=false -Denable-wayland=false -Denable-tools=false \
  -Dxkb-config-root=/usr/share/X11/xkb -Dx-locale-root=/usr/share/X11/locale
m wayland-protocols -Dtests=false
m pixman -Dtests=disabled -Ddemos=disabled -Dgtk=disabled -Dlibpng=disabled
git -C gamescope reset -q --hard
for p in /work/gs-patches/*.patch; do git -C gamescope apply "$p"; echo "applied $p"; done
m gamescope -Dc_args=-I/usr/local/include -Dcpp_args=-I/usr/local/include \
  -Dc_link_args=-Wl,-rpath,/opt/gamescope/lib -Dcpp_link_args=-Wl,-rpath,/opt/gamescope/lib \
  -Denable_openvr_support=false -Denable_tests=false -Dpipewire=enabled -Davif_screenshots=disabled \
  -Dbenchmark=disabled -Dwlroots:backends=libinput,x11 -Dwlroots:renderers=[] -Dwlroots:xwayland=enabled \
  -Dforce_fallback_for=wlroots,libliftoff,vkroots,libdisplay-info
git -C MangoHud reset -q --hard && git -C MangoHud clean -fdq src
for p in /work/mh-patches/*.patch; do git -C MangoHud apply "$p"; echo "applied $p"; done
m MangoHud -Dmangoapp=true -Dmangohudctl=true -Dwith_nvml=disabled -Dwith_xnvctrl=disabled -Dmangoplot=disabled \
  -Dtests=disabled -Dinclude_doc=false -Dwith_fex=true \
  -Dc_link_args=-Wl,-rpath,/opt/gamescope/lib -Dcpp_link_args=-Wl,-rpath,/opt/gamescope/lib
cd /opt/gamescope && rm -rf include lib/pkgconfig share/pkgconfig share/wayland-protocols share/aclocal share/man
strip --strip-unneeded bin/* lib/*.so* 2>/dev/null || true
tar -C / -czf /work/gamescope.tgz opt/gamescope
ls -la /work/gamescope.tgz'
mkdir -p "$P/scratch/gamescope"
docker cp $C:/work/gamescope.tgz "$P/scratch/gamescope/gamescope.tgz"
cp "$P/scratch/gamescope/gamescope.tgz" "$P/rootfs/gamescope.tgz"   # picked up by rootfs/configure_rootfs.sh
echo "OK scratch/gamescope/gamescope.tgz, rootfs/gamescope.tgz"
