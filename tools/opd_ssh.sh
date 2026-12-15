#!/bin/bash
# run a command on the tablet's Debian as user opd over USB network (password auth via expect)
# usage: tools/opd_ssh.sh 'command'      (password: opd2407; sudo uses the same)
P="$(cd "$(dirname "$0")/.." && pwd)"
exec expect -c "
set timeout 60
log_user 1
spawn ssh -q -o StrictHostKeyChecking=no -o UserKnownHostsFile=$P/.ssh_opd/known_hosts -o PreferredAuthentications=password -o PubkeyAuthentication=no opd@192.168.7.2 {$1}
expect {
  -re {password:} { send \"opd2407\r\"; exp_continue }
  -re {\[sudo\].*:} { send \"opd2407\r\"; exp_continue }
  eof
}
catch wait result
exit [lindex \$result 3]
"
