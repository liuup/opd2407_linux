#!/bin/bash
# copy files to the tablet's Debian as user opd over USB network (password auth via expect)
# usage: tools/opd_scp.sh SRC... DEST_ON_TABLET     e.g. tools/opd_scp.sh out_boot/extra_mods /home/opd/
P="$(cd "$(dirname "$0")/.." && pwd)"
dest="${@: -1}"; srcs=("${@:1:$#-1}")
exec expect -c "
set timeout 300
spawn scp -r -q -o StrictHostKeyChecking=no -o UserKnownHostsFile=$P/.ssh_opd/known_hosts -o PreferredAuthentications=password -o PubkeyAuthentication=no ${srcs[*]} opd@192.168.7.2:$dest
expect {
  -re {password:} { send \"opd2407\r\"; exp_continue }
  eof
}
catch wait result
exit [lindex \$result 3]
"
