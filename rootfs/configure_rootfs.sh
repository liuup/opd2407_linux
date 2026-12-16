#!/bin/bash
# Configure the Debian rootfs for OPD2407 (NBD root over USB, XFCE on mediatek-drm/simpledrm) and pack it
# into an ext4 image. Runs in the privileged debian:trixie container "rootfsbuild".
# usage: configure_rootfs.sh [image_size]   (default 8G, sparse)
set -euxo pipefail
R=/rootfs
IMG=/out/debian.img
SIZE=${1:-8G}
USER_NAME=opd
PASS=opd2407

for d in proc sys dev dev/pts; do mountpoint -q $R/$d || mount --bind /$d $R/$d; done
cleanup() { for d in dev/pts dev sys proc; do umount $R/$d 2>/dev/null || true; done; }
trap cleanup EXIT

echo opd2407 > $R/etc/hostname
cat > $R/etc/hosts <<EOF
127.0.0.1	localhost
127.0.1.1	opd2407
192.168.7.1	mac
::1		localhost ip6-localhost ip6-loopback
EOF

# root on NBD, mounted rw by the initramfs; no fsck (pass 0)
cat > $R/etc/fstab <<EOF
/dev/nbd0  /     ext4   noatime,errors=remount-ro  0 0
tmpfs      /tmp  tmpfs  nosuid,nodev,size=2G       0 0
EOF

# Wi-Fi provides direct internet; enable XInput2 touch scrolling/pinch-zoom in Firefox
rm -f $R/etc/apt/apt.conf.d/01proxy
cat > $R/etc/environment <<EOF
MOZ_USE_XINPUT2=1
EOF
# NetworkManager overwrites /etc/resolv.conf upon Wi-Fi connection
echo "# Managed by NetworkManager" > $R/etc/resolv.conf

# usb0 is configured by the initramfs (192.168.7.2/24, default via 192.168.7.1); ifupdown leaves it alone
cat > $R/etc/network/interfaces <<EOF
auto lo
iface lo inet loopback
# usb0: configured by the initramfs before switch_root -- do not manage here
EOF

# Xorg: opd-display.service (rootfs/overlay) loads mediatek-drm at boot and rewrites 20-display.conf;
# this initial copy points at the bootloader framebuffer (simpledrm) as the safe default
mkdir -p $R/etc/X11/xorg.conf.d
rm -f $R/etc/X11/xorg.conf.d/20-simpledrm.conf
cat > $R/etc/X11/xorg.conf.d/20-display.conf <<EOF
Section "Device"
    Identifier "simpledrm"
    Driver     "modesetting"
    Option     "kmsdev" "/dev/dri/by-path/platform-simple-framebuffer.0-card"
    Option     "AccelMethod" "none"
    Option     "ShadowFB" "true"
EndSection
Section "ServerFlags"
    Option "BlankTime" "0"
    Option "StandbyTime" "0"
    Option "SuspendTime" "0"
    Option "OffTime" "0"
EndSection
EOF

# lightdm: autologin into XFCE
mkdir -p $R/etc/lightdm/lightdm.conf.d
cat > $R/etc/lightdm/lightdm.conf.d/50-opd2407.conf <<EOF
[Seat:*]
autologin-user=$USER_NAME
autologin-user-timeout=0
autologin-session=xfce
user-session=xfce
xserver-command=/usr/local/bin/opd-Xorg -nolisten tcp -dpi 192
EOF

# VNC (password $PASS) so the desktop can be driven from the Mac until touch works
cat > $R/etc/systemd/system/x11vnc.service <<EOF
[Unit]
Description=x11vnc on the lightdm display (:0), USB network only
After=lightdm.service
Requires=lightdm.service

[Service]
ExecStart=/usr/bin/x11vnc -display :0 -auth /var/run/lightdm/root/:0 -forever -shared -rfbauth /etc/x11vnc.pass -rfbport 5900 -listen 192.168.7.2 -scale 1/2 -noxdamage -quiet
Restart=always
RestartSec=3

[Install]
WantedBy=graphical.target
EOF

# serial autologin drop-in for ttyGS0 lives in rootfs/overlay (copied below)

chroot $R /bin/bash -euxc "
export DEBIAN_FRONTEND=noninteractive
sed -i 's/^# *\(en_US.UTF-8\)/\1/; s/^# *\(zh_CN.UTF-8\)/\1/' /etc/locale.gen
locale-gen
echo LANG=en_US.UTF-8 > /etc/default/locale
echo LANG=en_US.UTF-8 > /etc/locale.conf
ln -sf /usr/share/zoneinfo/America/New_York /etc/localtime
echo America/New_York > /etc/timezone

echo root:$PASS | chpasswd
GRPS=\$(for g in sudo video audio input render plugdev netdev; do getent group \$g >/dev/null && printf %s, \$g; done)
id $USER_NAME >/dev/null 2>&1 || useradd -m -s /bin/bash -G \${GRPS%,} $USER_NAME
echo $USER_NAME:$PASS | chpasswd

x11vnc -storepasswd $PASS /etc/x11vnc.pass
chmod 600 /etc/x11vnc.pass

mkdir -p /etc/systemd/system/getty.target.wants
ln -sf /lib/systemd/system/serial-getty@.service /etc/systemd/system/getty.target.wants/serial-getty@ttyGS0.service

systemctl set-default graphical.target
systemctl enable lightdm x11vnc ssh
# nothing to sync time with (no NAT); the initramfs sets the clock from the Mac / the MT6685 RTC
systemctl mask systemd-timesyncd.service 2>/dev/null || true
"

# OPD2407 overlay: extra kernel modules (thermal, I2C/MT6375 ADC + charger, RTC), opd-powerd, opd-status
# (built by the kernel module build; see rootfs/overlay and patches/)
if [ -d /out/overlay ]; then
  cp -a --no-preserve=ownership /out/overlay/. $R/
  chroot $R /bin/bash -euxc '
    update-alternatives --set regulatory.db /lib/firmware/regulatory.db-upstream || true
    depmod -a 6.1.128 || true
    systemctl enable opd-nbd-watch opd-display opd-gpu opd-sensors opd-autobrightness opd-standby opd-powerd opd-tp-fw opd-wifi opd-bt-bridge opd-audio NetworkManager bluetooth
  '
fi

# own Mesa (PanVK-kbase + Zink + llvmpipe, tools/build_mesa.sh -> rootfs/mesa-opd.tgz) in /opt/mesa-opd; picked up
# through overlay/etc/ld.so.conf.d/00-opd-mesa.conf and the PanVK ICD. Without it Debian's Mesa (llvmpipe) is used.
if [ -f /out/mesa-opd.tgz ]; then
  tar -C $R -xzf /out/mesa-opd.tgz
  chroot $R ldconfig
fi

# gamescope (tools/build_gamescope.sh -> rootfs/gamescope.tgz) in /opt/gamescope, used by opd-game (gs=WxH)
if [ -f /out/gamescope.tgz ]; then
  tar -C $R -xzf /out/gamescope.tgz
fi

# per-user XFCE defaults: 2x HiDPI, hdpi window decorations, skip the panel first-run dialog
H=$R/home/$USER_NAME
X=$H/.config/xfce4/xfconf/xfce-perchannel-xml
mkdir -p $X
cat > $X/xsettings.xml <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xsettings" version="1.0">
  <property name="Gdk" type="empty">
    <property name="WindowScalingFactor" type="int" value="2"/>
  </property>
  <property name="Xft" type="empty">
    <property name="DPI" type="int" value="96"/>
  </property>
  <property name="Net" type="empty">
    <property name="ThemeName" type="string" value="Adwaita"/>
    <property name="IconThemeName" type="string" value="Adwaita"/>
  </property>
</channel>
EOF
cat > $X/xfwm4.xml <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xfwm4" version="1.0">
  <property name="general" type="empty">
    <property name="theme" type="string" value="Default-xhdpi"/>
    <property name="use_compositing" type="bool" value="false"/>
  </property>
</channel>
EOF
cp $R/etc/xdg/xfce4/panel/default.xml $X/xfce4-panel.xml
# PulseAudio/PipeWire volume plugin (plugin-19, before the clock; it also handles the volume keys)
# the brightness launcher (plugin-21, opd-brightness slider) and the battery monitor (plugin-20,
# reads /sys/class/power_supply/battery from opd_battery.ko)
chroot $R python3 - ${X#$R}/xfce4-panel.xml <<'PY'
import re, sys
p = sys.argv[1]; s = open(p).read()
s = s.replace('<value type="int" value="6"/>', '<value type="int" value="6"/>\n        <value type="int" value="19"/>\n        <value type="int" value="21"/>\n        <value type="int" value="20"/>', 1)
s = s.replace('<property name="plugins" type="empty">',
              '<property name="plugins" type="empty">\n    <property name="plugin-19" type="string" value="pulseaudio">\n'
              '      <property name="enable-keyboard-shortcuts" type="bool" value="true"/>\n    </property>\n'
              '    <property name="plugin-20" type="string" value="battery"/>\n'
              '    <property name="plugin-21" type="string" value="launcher">\n'
              '      <property name="items" type="array"><value type="string" value="opd-brightness.desktop"/></property>\n'
              '    </property>', 1)
open(p, 'w').write(s)
PY
mkdir -p $H/.config/xfce4/panel/launcher-21 $H/Desktop
for d in brightness soundtest rotate-toggle; do
  install -m 755 $R/usr/share/applications/opd-$d.desktop $H/Desktop/
done
cp $R/usr/share/applications/opd-brightness.desktop $H/.config/xfce4/panel/launcher-21/
cat > $X/xfce4-screensaver.xml <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xfce4-screensaver" version="1.0">
  <property name="saver" type="empty"><property name="enabled" type="bool" value="false"/></property>
  <property name="lock" type="empty"><property name="enabled" type="bool" value="false"/></property>
</channel>
EOF
cat > $X/xfce4-keyboard-shortcuts.xml <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<channel name="xfce4-keyboard-shortcuts" version="1.0">
  <property name="commands" type="empty">
    <property name="custom" type="empty">
      <property name="override" type="bool" value="true"/>
    </property>
  </property>
</channel>
EOF
cat > $H/.config/xfce4/helpers.rc <<EOF
WebBrowser=firefox
EOF
chroot $R chown -R $USER_NAME:$USER_NAME /home/$USER_NAME

cleanup
trap - EXIT

# pack: sparse ext4 image populated straight from the directory (no loop mount needed)
rm -f $IMG
truncate -s $SIZE $IMG
mkfs.ext4 -q -F -L opdroot -b 4096 -E lazy_itable_init=0,lazy_journal_init=0 -d $R $IMG
e2fsck -fn $IMG
ls -ls $IMG
echo CONFIGURE_OK
