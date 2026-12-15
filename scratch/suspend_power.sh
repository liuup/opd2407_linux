#!/bin/sh
# measure battery drain over one s2idle cycle via the MT6375 coulomb counter
# usage: suspend_power.sh [seconds] [keepwdt]   (calls suspend_test2.sh, which arms the RTC alarm)
# the charger is put into HZ (input off) meanwhile, so the battery carries the whole load even with USB attached
S=${1:-120}
CAR=/sys/module/opd_battery/parameters/car_uah
HZ=/sys/module/opd_mt6375_chg/parameters/hz
echo 1 > $HZ; sleep 2
c0=$(cat $CAR); t0=$(date +%s.%N)
/root/suspend_test2.sh $S $2 >/dev/null 2>&1
c1=$(cat $CAR); t1=$(date +%s.%N)
echo 0 > $HZ
awk -v c0=$c0 -v c1=$c1 -v t0=$t0 -v t1=$t1 'BEGIN{d=c0-c1; t=t1-t0; printf "drain %.0f uAh in %.1f s -> avg %.1f mA\n", d, t, d*3.6/t}'
journalctl -b --since "-$((S + 60))s" -o short-monotonic | grep -E "PM: suspend (entry|exit)|returned from sleep"
