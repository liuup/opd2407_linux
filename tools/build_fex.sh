#!/bin/bash
# Build FEX-Emu (x86/x86-64 emulator for Steam) for the tablet in an arm64 trixie container (fexbuild).
# Output: scratch/fex/fex-opt.tgz (/opt/fex). Install on the tablet:
#   tools/opd_root.sh 'tar xzf - -C / && cp /opt/fex/lib/binfmt.d/FEX-x86*.conf /etc/binfmt.d/ &&
#     echo /opt/fex/lib > /etc/ld.so.conf.d/10-fex.conf && ldconfig && systemctl restart systemd-binfmt' < scratch/fex/fex-opt.tgz
# x86 rootfs: FEX Ubuntu 24.04 erofs in /opt/fex-rootfs (fstab loop mount), ~/.fex-emu/Config.json RootFS=/opt/fex-rootfs/ubuntu2404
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
  pkg-config python3 python3-setuptools nasm libssl-dev libepoxy-dev libsdl2-dev >/dev/null'
docker exec $C sh -c "cd /root && { [ -d FEX ] || git clone -q --depth 1 -b $TAG https://github.com/FEX-Emu/FEX.git; } &&
  cd FEX && git submodule update --init --depth 1 -q"
docker exec $C sh -c 'cd /root/FEX && cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/opt/fex \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DBUILD_TESTING=OFF -DBUILD_FEXCONFIG=OFF -DBUILD_THUNKS=OFF \
  -DENABLE_LTO=ON -DENABLE_CCACHE=OFF > /out/cmake.log 2>&1 &&
  ninja -C build > /out/build.log 2>&1 &&
  rm -rf /root/stage && DESTDIR=/root/stage ninja -C build install >/dev/null &&
  cd /root/stage && tar czf /out/fex-opt.tgz --exclude=opt/fex/include opt'
ls -la "$P/scratch/fex/fex-opt.tgz"
