#!/bin/bash
# Load the MTK display stack step by step (modules in /usr/local/lib/opd-display/modules).
# usage: disp_load.sh ORDER_FILE [STOP_BEFORE_MODULE]
# Logs every step to /var/log/opd-disp/ and syncs, so a hang/reset still leaves a trace.
ORDER=$1; STOP=$2; D=/usr/local/lib/opd-display/modules; L=/var/log/opd-disp
mkdir -p $L; n=0
dmesg -c > /dev/null
while read -r m; do
  [ -z "$m" ] && continue
  [ "$m" = "$STOP" ] && { echo "stop before $m"; break; }
  n=$((n+1))
  if [ "${m#reprobe:}" != "$m" ]; then   # "reprobe:DEV": retry a deferred platform device (DSI after the panel driver)
    echo "[$n] reprobe ${m#reprobe:}" | tee -a $L/load.log; sync
    echo "${m#reprobe:}" > /sys/bus/platform/drivers_probe
    sleep 2; dmesg -c > $L/step$(printf %02d $n)_reprobe.log; sync
    grep -iE "error|fail|fault|timeout|Unable|BUG|WARNING" $L/step$(printf %02d $n)_reprobe.log | grep -v "iommu: debug" | head -6 | sed "s/^/    /"
    continue
  fi
  if grep -qE "^${m//-/_} " <(sed 's/-/_/g' /proc/modules); then echo "[$n] $m already loaded"; continue; fi
  echo "[$n] insmod $m" | tee -a $L/load.log; sync
  if ! insmod $D/$m.ko >> $L/load.log 2>&1; then
    echo "[$n] FAILED $m: $(tail -1 $L/load.log)"; dmesg | tail -15 | tee $L/fail_$m.log; sync; exit 1
  fi
  sleep 0.3
  dmesg -c > $L/step$(printf %02d $n)_$m.log; sync
  grep -iE "error|fail|fault|timeout|deferred|Unable|BUG|WARNING" $L/step$(printf %02d $n)_$m.log | head -4 | sed "s/^/    /"
done < $ORDER
echo done
