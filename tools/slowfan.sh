#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Noah Christian
# Hold the fan at 40, 20 and 10% for 20 s each, and print the speed that Linux
# reads beside the speed and pulses that the microcontroller counts. About 65 s. RPM is revolutions per minute.
#   sudo bash slowfan.sh        on the board, with the processor idle
[ -n "$ROOT" ] || [ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
for z in ${ROOT}/sys/class/thermal/thermal_zone*; do
  [ "$(cat $z/type)" = cpuss-0-0-thermal ] && Z=$z; done
for c in ${ROOT}/sys/class/thermal/cooling_device*; do
  [ "$(cat $c/type)" = emc2305_fan ] && STEP=$c/cur_state; done
P=$(ls ${ROOT}/sys/class/hwmon/*/pwm1); H=${P%/pwm1}
[ -n "$Z" ] && [ -w "$P" ] && [ -w "$STEP" ] || { echo "fan or sensor not found"; exit 1; }
OLD=$(cat $Z/policy); WAS=$(cat $P); WASSTEP=$(cat $STEP)
back(){
  # Below 38 C, leave the fan off: Linux turns it on at 38 C, but it does not
  # turn off a fan that was put back on below that.
  [ "$(cat $Z/temp)" -lt 38000 ] && { WAS=0; WASSTEP=0; }
  echo $WASSTEP > $STEP; echo $WAS > $P; echo $OLD > $Z/policy
  echo "put back: drive $(cat $P), step $(cat $STEP), policy $(cat $Z/policy), sensor $(cat $Z/mode)"; }
page(){ sudo -u arduino -H /home/arduino/.local/bin/cov pageproxy --fetch index | sed 's/<[^>]*>/ /g'; }
count(){ page | grep "Fan pulses" | tr -dc 0-9; }
trap back EXIT; trap 'exit 1' INT TERM HUP
echo user_space > $Z/policy && echo 0 > $STEP || exit 1
for d in 102 51 26; do
  echo $d > $P || exit 1; sleep ${WAIT:-8}
  [ "$(cat $P)" = $d ] || { echo "asked for $d, the drive is $(cat $P)"; exit 1; }
  T=$(cat $Z/temp); [ "$T" -lt 37000 ] || { echo "too warm: $T"; exit 1; }
  a=$(count); t0=$(date +%s%N); sleep ${WAIT:-10}; b=$(count); t1=$(date +%s%N)
  echo "drive $d: Linux reads $(cat $H/fan1_input); pulses give $(( (b-a)*30*1000000000/(t1-t0) )) RPM; page says:$(page | grep 'RPM')"
done
