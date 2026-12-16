#!/bin/bash
# Debian 13 (trixie) arm64 + XFCE rootfs for OPD2407; runs in privileged debian:trixie container
set -euxo pipefail
R=/rootfs
M=http://deb.debian.org/debian
[ -x $R/usr/bin/apt-get ] || debootstrap --arch=arm64 --variant=minbase \
  --include=systemd-sysv,udev,dbus,kmod,iproute2,iputils-ping,procps,less,nano,sudo,ca-certificates,locales,openssh-server,ifupdown \
  trixie $R $M
cat > $R/etc/apt/sources.list <<S
deb $M trixie main contrib non-free non-free-firmware
deb $M trixie-updates main contrib non-free non-free-firmware
deb http://security.debian.org/debian-security trixie-security main contrib non-free non-free-firmware
S
for d in proc sys dev dev/pts; do mountpoint -q $R/$d || mount --bind /$d $R/$d; done
cp /etc/resolv.conf $R/etc/resolv.conf
chroot $R /bin/bash -euxc '
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
  xserver-xorg-core xserver-xorg-input-libinput xinit x11-xserver-utils xauth \
  xfce4 xfce4-terminal xfce4-session xfwm4 xfdesktop4 xfce4-panel thunar \
  dbus-x11 dbus-user-session at-spi2-core adwaita-icon-theme fonts-dejavu-core fonts-wqy-microhei \
  lightdm lightdm-gtk-greeter x11vnc polkitd pkexec \
  onboard xinput evtest unclutter-xfixes unclutter-startup systemd-zram-generator xdotool x11-utils \
  xwayland libsdl2-2.0-0 libseat1 libxcb-errors0 libeis1 libluajit-5.1-2 libglfw3 \
  wpasupplicant iw wireless-regdb rfkill network-manager network-manager-applet bluez blueman \
  pipewire-audio libspa-0.2-bluetooth alsa-utils pavucontrol xfce4-pulseaudio-plugin upower xfce4-battery-plugin \
  firefox-esr curl htop usbutils pciutils file
apt-get clean
'
for d in dev/pts dev sys proc; do umount $R/$d || true; done
echo ROOTFS_BUILD_OK
