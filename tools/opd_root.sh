#!/bin/bash
# run a command on the tablet as root over the USB network (key auth, .ssh_opd/id_ed25519)
P="$(cd "$(dirname "$0")/.." && pwd)"
exec ssh -q -o BatchMode=yes -o ConnectTimeout=5 -o StrictHostKeyChecking=no -o UserKnownHostsFile="$P/.ssh_opd/known_hosts" -i "$P/.ssh_opd/id_ed25519" root@192.168.7.2 "$@"
