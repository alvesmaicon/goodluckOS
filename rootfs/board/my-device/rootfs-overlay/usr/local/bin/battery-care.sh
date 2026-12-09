#!/bin/sh
# battery-care.sh [limit] [floor] [low] [critical] [off] - on a computer's USB, charge up to <limit> % (90) and
# then stop, so a console left on the data cable for days doesn't sit full and warm. Charging comes back when the
# cable comes out, or at <floor> % (50) if a game drains the battery while still on it. A charger with no computer
# behind it charges to full as before. On battery it warns at <low> (15) and <critical> % (5), and once the
# battery is empty closes the app and powers off before the PMIC cuts the power: by its voltage, or at <off> % (2)
# where the gauge can't learn. It also learns the battery's resistance and, where the driver takes it (the
# RK817's), its capacity. Started at boot by S32battery-care.
LIMIT=${1:-90}
FLOOR=${2:-50}
LOW=${3:-15}
CRITICAL=${4:-5}
OFF=${5:-2}
# empty: the battery with no load would read EMPTY mV (about 3 % left on the R36H's), or it reads CUT mV under one
EMPTY=3300
CUT=3200
# full: charged with the console off, it powers on reading FULL mV with no load
FULL=4100
# the battery and the USB input by type: axp20x-battery and axp20x-usb on the A33, rk817-battery and
# rk817-charger on the RK3326
supply() { for p in /sys/class/power_supply/*; do [ "$(cat $p/type 2>/dev/null)" = "$1" ] && { echo $p; return; }; done; }
B=$(supply Battery)
U=$(supply USB)
UDC=/sys/class/udc/$(ls /sys/class/udc 2>/dev/null | head -n 1)/state
DIR=/var/lib/battery-care
BV=$B/voltage_now; [ -f $BV ] || BV=$B/voltage_avg   # the RK817 has only the averages
BI=$B/current_now; [ -f $BI ] || BI=$B/current_avg

charge() {
    # status turns the PMIC's charger on or off, but reading it back gives the current's direction
    case $1 in on) echo Charging > $B/status ;; off) echo "Not charging" > $B/status ;; esac
    logger -t battery-care "charging $1: $2"
}

# the panel over every app lasts 1.5 s: written each second to stay up for about 4 s
panel() {
    for n in 1 2 3; do /usr/local/bin/osd-notify.sh battery $1; sleep 1; done
}

warn() {
    warned=$1
    logger -t battery-care "low battery: $cap %"
    panel $cap
}

# the app gets SIGTERM and up to 15 s to save and close, as from its own menu, then the console powers off
power_off() {
    logger -t battery-care "powering off at $cap % ($v mV, $i mA)"
    panel off
    /usr/local/bin/appctl stop-application
    n=0
    while [ $n -lt 15 ] && /usr/local/bin/appctl status | grep -q '^application'; do sleep 1; n=$((n + 1)); done
    exec /usr/local/bin/power-action.sh poweroff
}

# the resistance in mOhm from load steps (an app starting, a cable coming in): dV/dI, away from full
learn() {
    read v < $BV; read i < $BI
    v=$((v / 1000)); i=$((i / 1000)); di=$((i - pi))
    if [ $pv -lt 4150 ] && [ $v -lt 4150 ] && { [ $di -ge 100 ] || [ $di -le -100 ]; }; then
        r=$(((v - pv) * 1000 / di))
        if [ $r -ge 50 ] && [ $r -le 2000 ]; then
            # the first steps are averaged, then each moves the estimate by an eighth
            steps=$((steps + 1)); k=$steps; [ $k -gt 8 ] && k=8
            rdc=$((rdc + (r - rdc) / k))
            d=$((rdc - set)); [ $d -lt 0 ] && d=$((-d))
            if [ $((d * 20)) -gt $set ] && { [ ! -e $B/resistance ] || echo $((rdc * 1000)) > $B/resistance; }; then
                set=$rdc; echo $rdc > $DIR/resistance
                logger -t battery-care "battery resistance $rdc mOhm"
            fi
        fi
    fi
    pv=$v; pi=$i
}

# At empty the gauge should count <off> % left: one counting more took the battery for bigger than it is, one at
# zero before it took it for smaller (what came out after zero is in drawn, mA*s). Only a discharge counted from a
# full battery tells (anchor 100); each one moves the capacity by a quarter, the first ones more.
capacity() {
    [ $anchor = 100 ] || return
    read full < $B/charge_full; read now < $B/charge_now
    full=$((full / 1000)); left=$((now / 1000 - drawn / 3600))
    m=$(((full - left) * 100 / (100 - OFF)))
    [ $m -lt $((full * 2 / 3)) ] && m=$((full * 2 / 3))
    [ $m -gt $((full * 3 / 2)) ] && m=$((full * 3 / 2))
    k=$((learned + 1)); [ $k -gt 4 ] && k=4
    new=$((full + (m - full) / k))
    [ $design -gt 0 ] && [ $new -gt $design ] && new=$design
    if echo $((new * 1000)) > $B/charge_full; then
        learned=$((learned + 1)); echo "$new $learned" > $DIR/capacity
        logger -t battery-care "battery capacity $new mAh (was $full, $left mAh left at empty)"
    fi
}

# the count goes on from what an empty battery holds: the next power on shows <off> %, whatever it counted
reserve() {
    read full < $B/charge_full
    echo $((full / 100 * OFF)) > $B/charge_now
    anchor=$OFF; echo $anchor > $DIR/anchor
}

mkdir -p $DIR
rdc=; read rdc < $DIR/resistance 2>/dev/null
if [ -n "$rdc" ]; then
    [ -e $B/resistance ] && echo $((rdc * 1000)) > $B/resistance
    steps=8
elif [ -e $B/resistance ]; then
    read rdc < $B/resistance; rdc=$((rdc / 1000)); steps=0
else
    rdc=150; steps=0   # until measured: the R36H's is 145
fi
set=$rdc; pv=9999; pi=0

read cap < $B/capacity
gauge=
if [ -f $B/charge_full ] && [ -f $B/charge_now ]; then
    gauge=1
    design=0; read design < $B/charge_full_design 2>/dev/null; design=$((design / 1000))
    # the driver keeps it while the battery does: back after one ran flat
    cf=; learned=0; read cf learned < $DIR/capacity 2>/dev/null
    read full < $B/charge_full
    [ -n "$cf" ] && [ $cf != $((full / 1000)) ] && echo $((cf * 1000)) > $B/charge_full
    # a level away from the one at power off (S32battery-care) was charged with the console off, and the count
    # only added what went in: the battery is full (anchor 100) if it powered on at a full one's voltage, and
    # still reads near it (after a reset the PMIC's power-on reading is an old one)
    anchor=0; read anchor < $DIR/anchor 2>/dev/null
    last=; read last < $DIR/last 2>/dev/null
    d=$((cap - ${last:-200})); [ $d -lt 0 ] && d=$((-d))
    if [ $d -gt 3 ]; then
        anchor=0
        vb=0; ib=0; read vb < $B/voltage_boot 2>/dev/null; read ib < $B/current_boot 2>/dev/null
        vb=$((vb / 1000)); ib=$((ib / 1000)); read v < $BV; read i < $BI; v=$((v / 1000)); i=$((i / 1000))
        if [ $cap -gt ${last:-0} ] && [ $((vb - ib * rdc / 1000)) -ge $FULL ] &&
            [ $((v - i * rdc / 1000)) -ge $((FULL - 50)) ] && cat $B/charge_full > $B/charge_now; then
            anchor=100
            logger -t battery-care "full at power on ($vb mV, $ib mA): the gauge had $cap %"
        fi
        echo $anchor > $DIR/anchor
    fi
fi

charge on "start"
held=0
host=0
warned=101
drained=0
empty=0
drawn=0
read up _ < /proc/uptime; was=${up%.*}
while :; do
    learn
    read usb < $U/online
    read cap < $B/capacity
    read up _ < /proc/uptime; up=${up%.*}
    state=; read state < $UDC 2>/dev/null
    if [ "$usb" != 1 ]; then
        host=0
        [ $held = 1 ] && { held=0; charge on "cable out at $cap %"; }
    else
        # a computer enumerates the gadget and a charger never does; once seen, it counts until the cable comes
        # out, so also while the computer sleeps
        [ "$state" = configured ] && host=1
        if [ $held = 0 ]; then
            [ $host = 1 ] && [ "$cap" -ge "$LIMIT" ] && { held=1; charge off "on a computer at $cap %"; }
        elif [ "$cap" -le "$FLOOR" ]; then
            held=0
            charge on "down to $cap % on the cable"
        fi
    fi
    # what still flows once the count is at zero, both ways: it can't go under it
    now=1; [ -n "$gauge" ] && [ "$cap" = 0 ] && read now < $B/charge_now
    [ "$now" = 0 ] && drawn=$((drawn - i * (up - was))) || drawn=0
    was=$up
    low=0; { [ $((v - i * rdc / 1000)) -le $EMPTY ] || [ $v -le $CUT ]; } && low=1
    st=; { [ "$cap" -le "$LOW" ] || [ $low = 1 ] || { [ -n "$gauge" ] && [ "$cap" -ge 99 ]; }; } && read st < $B/status
    # on battery: each warning once until it charges again, and empty twice in a row to power off
    if [ "$st" = Discharging ]; then
        [ $low = 1 ] && empty=$((empty + 1)) || empty=0
        [ "$cap" -le "$OFF" ] && drained=$((drained + 1)) || drained=0
        if [ $empty -ge 2 ]; then
            [ -n "$gauge" ] && { capacity; reserve; }
            power_off
        elif [ $drained -ge 2 ] && [ -z "$gauge" ]; then
            power_off
        elif [ "$cap" -le "$CRITICAL" ] && [ $warned -gt "$CRITICAL" ]; then
            warn $CRITICAL
        elif [ "$cap" -le "$LOW" ] && [ $warned -gt "$LOW" ]; then
            warn $LOW
        fi
    else
        drained=0; empty=0
        # full: the driver sets the count to the capacity
        [ "$st" = Full ] && [ -n "$gauge" ] && [ $anchor != 100 ] && { anchor=100; echo 100 > $DIR/anchor; }
        [ "$cap" -ge $((LOW + 5)) ] && warned=101
    fi
    sleep 10
done
