#!/bin/bash
# Build FEX-Emu (x86/x86-64 emulator for Steam) with GL/Vulkan/drm thunks for the tablet in an arm64 trixie
# container (fexbuild). Guest (x86/i386) thunk libraries are cross-built with clang against Debian multiarch
# amd64/i386 -dev packages (X86_DEV_ROOTFS=/). Applies patches/fex/*.patch.
# Output: scratch/fex/fex-opt.tgz (/opt/fex). Install on the tablet:
#   tools/opd_root.sh 'tar xzf - -C / && cp /opt/fex/lib/binfmt.d/FEX-x86*.conf /etc/binfmt.d/ &&
#     echo /opt/fex/lib > /etc/ld.so.conf.d/10-fex.conf && ldconfig && systemctl restart systemd-binfmt' < scratch/fex/fex-opt.tgz
# x86 rootfs: FEX Ubuntu 24.04 erofs in /opt/fex-rootfs (fstab loop mount).
# ~/.fex-emu/Config.json: {"Config":{"RootFS":"/opt/fex-rootfs/ubuntu2404"},"ThunksDB":{"GL":1,"Vulkan":1,"drm":1}}
# ~/.fex-emu/ThunksDB.json (rootfs/overlay/etc/skel): extra overlay paths for Steam's pressure-vessel container.
set -e
P="$(cd "$(dirname "$0")/.." && pwd)"
TAG=${FEX_TAG:-FEX-2612.1}
C=fexbuild
mkdir -p "$P/scratch/fex"
if ! docker inspect $C >/dev/null 2>&1; then
  docker run -d --name $C -v "$P/scratch/fex:/out" debian:trixie sleep infinity >/dev/null
fi
docker start $C >/dev/null
docker exec $C sh -c 'apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq git cmake ninja-build clang lld llvm \
  pkg-config python3 python3-setuptools nasm libssl-dev libepoxy-dev libsdl2-dev libclang-dev llvm-dev clang-tools >/dev/null'
# multiarch -dev packages: host (arm64) side for the host thunks, amd64/i386 for the guest thunks
docker exec $C sh -c 'dpkg --add-architecture amd64 && dpkg --add-architecture i386 && apt-get update -qq &&
  P="libgl-dev libegl-dev libvulkan-dev libdrm-dev libx11-dev libx11-xcb-dev libxcb1-dev libxrandr-dev libwayland-dev
     libasound2-dev libxshmfence-dev libc6-dev libstdc++-14-dev libgcc-14-dev"; A=""
  for p in $P; do A="$A $p:amd64 $p:i386"; done
  DEBIAN_FRONTEND=noninteractive apt-get install -y -qq $P $A >/dev/null'
docker exec $C mkdir -p /root/patches
for f in "$P"/patches/fex/*.patch; do docker cp "$f" $C:/root/patches/; done
docker exec $C sh -c "cd /root && { [ -d FEX ] || git clone -q --depth 1 -b $TAG https://github.com/FEX-Emu/FEX.git; } &&
  cd FEX && git submodule update --init --depth 1 -q && git checkout -q -- . && for f in /root/patches/*.patch; do git apply \$f; done"
docker exec $C sh -c 'cd /root/FEX && cmake -S . -B build-thunks -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/fex \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DBUILD_TESTING=OFF -DBUILD_FEXCONFIG=OFF -DBUILD_THUNKS=ON -DENABLE_CLANG_THUNKS=ON -DX86_DEV_ROOTFS=/ \
  -DENABLE_LTO=ON -DENABLE_CCACHE=OFF > /out/cmake.log 2>&1 &&
  ninja -C build-thunks > /out/build.log 2>&1 &&
  rm -rf /root/stage && DESTDIR=/root/stage ninja -C build-thunks install >/dev/null &&
  cd /root/stage && tar czf /out/fex-opt.tgz --exclude=opt/fex/include opt'
ls -la "$P/scratch/fex/fex-opt.tgz"
