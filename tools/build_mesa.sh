#!/bin/bash
# Build the own Mesa for the tablet (PanVK-kbase + Zink + llvmpipe, GBM/EGL/GLX) into /opt/mesa-opd and pack it as
# scratch/gpu/mesa-opd/mesa-opd.tgz + rootfs/mesa-opd.tgz (on a running tablet: tar -C / -xzf mesa-opd.tgz; ldconfig).
#
# Sources: panvk-g615 (https://github.com/VagnerSilva/panvk-g615, tag 3.0.0) cloned to scratch/gpu/panvk-g615-src;
# its sources.lock pins Mesa 651a12d357 and its apply-patches.sh adds the G615 series (227 patches, profile
# g615-v11-csf), then patches/mesa/*.patch go on top. Builds in an arm64 debian:trixie container "mesabuild"
# (created on first use; /work lives in the container).
#
# usage: tools/build_mesa.sh [--debug]     (--debug: keep debug info, ~75 MB instead of ~13 MB)
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"
PV="$P/scratch/gpu/panvk-g615-src"
C=mesabuild
DEBUG=false
[ "${1:-}" = --debug ] && DEBUG=true

[ -f "$PV/sources.lock" ] || {
  echo "missing $PV: git clone --depth 1 --branch 3.0.0 https://github.com/VagnerSilva/panvk-g615 $PV" >&2
  exit 1
}

if ! docker inspect $C >/dev/null 2>&1; then
  docker run -d --name $C --platform linux/arm64 debian:trixie sleep infinity
  docker exec $C bash -c 'apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    bindgen bison ca-certificates cargo cbindgen clang flex git glslang-tools libclang-cpp-dev libclang-dev \
    libclc-19-dev libdrm-dev libelf-dev libexpat1-dev libglvnd-dev libllvmspirvlib-19-dev libudev-dev libwayland-dev \
    libwayland-egl-backend-dev libx11-dev libx11-xcb-dev libxcb-dri3-dev libxcb-glx0-dev libxcb-present-dev \
    libxcb-randr0-dev libxcb-shm0-dev libxcb-sync-dev libxcb-xfixes0-dev libxext-dev libxfixes-dev libxrandr-dev \
    libxshmfence-dev libxxf86vm-dev llvm-dev llvm-spirv-19 meson ninja-build patch pkg-config python3 python3-mako \
    python3-packaging python3-ply python3-pycparser python3-yaml rustc spirv-tools wayland-protocols zlib1g-dev'
fi
docker start $C >/dev/null

# panvk-g615 scripts / series / meson files (the clone's apps, logs, ... are not needed)
docker exec $C mkdir -p /work/pv /work/logs
for d in scripts patches profiles meson sources.lock; do docker cp "$PV/$d" $C:/work/pv/; done
docker exec $C rm -rf /work/opd-patches
docker cp "$P/patches/mesa" $C:/work/opd-patches

docker exec -e DEBUG=$DEBUG $C bash -euo pipefail -c '
cd /work
git config --global user.name build >/dev/null; git config --global user.email build@localhost >/dev/null
if ! git -C mesa log -1 --format=%s 2>/dev/null | grep -q "^panvk-g615 series$"; then
  rm -rf mesa
  pv/scripts/fetch-mesa.sh /work > logs/fetch.log 2>&1
  pv/scripts/apply-patches.sh --profile g615-v11-csf --mesa /work/mesa --with-kbase-sync > logs/patch.log 2>&1
  git -C mesa add -A && git -C mesa commit -qm "panvk-g615 series"
fi
# own patches on top of the series commit
git -C mesa reset -q --hard && git -C mesa clean -fdq -- src
for p in opd-patches/*.patch; do git -C mesa apply --whitespace=nowarn "/work/$p"; echo "applied $p"; done

OPTS="-Dprefix=/opt/mesa-opd -Dbuildtype=release -Db_ndebug=true -Ddebug=$DEBUG -Dpanfrost-rust=true
  -Dplatforms=x11,wayland -Dgallium-drivers=zink,llvmpipe,softpipe -Dvulkan-drivers=panfrost -Dpanfrost-kmds=kbase
  -Dglx=dri -Degl=enabled -Dgbm=enabled -Dgles1=disabled -Dgles2=enabled -Dopengl=true -Dglvnd=enabled
  -Dllvm=enabled -Dmesa-clc=enabled -Dprecomp-compiler=enabled -Dzstd=disabled -Dlibunwind=disabled -Dvalgrind=disabled"
if [ -f build/build.ninja ]; then
  meson configure build $OPTS > logs/meson.log 2>&1
else
  meson setup build mesa --native-file pv/meson/linux-aarch64-native.ini $OPTS > logs/meson.log 2>&1
fi
ninja -C build > logs/ninja.log 2>&1 || { tail -30 logs/ninja.log; exit 1; }
rm -rf stage && DESTDIR=/work/stage ninja -C build install > logs/install.log 2>&1
rm -rf stage/opt/mesa-opd/include stage/opt/mesa-opd/lib/pkgconfig
tar -C stage -czf mesa-opd.tgz opt
ls -la mesa-opd.tgz'
mkdir -p "$P/scratch/gpu/mesa-opd"
docker cp $C:/work/mesa-opd.tgz "$P/scratch/gpu/mesa-opd/mesa-opd.tgz"
cp "$P/scratch/gpu/mesa-opd/mesa-opd.tgz" "$P/rootfs/mesa-opd.tgz"   # picked up by rootfs/configure_rootfs.sh
echo "OK scratch/gpu/mesa-opd/mesa-opd.tgz, rootfs/mesa-opd.tgz"
