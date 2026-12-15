#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Robert Nisipeanu
# libwocpatch.so against a test program (target.c): all or nothing, only the
# plan's program, the result file, the redirects, Android Auto's receive
# buffer (fstatfail.c fails fstat); its guidance hooks against
# stand-ins of the Cinemo SDK and vsomeip (guide.c, someip.cpp); this fork's phone turn card (pc.c).
# Run by `make test-preload` in the unit's
# toolchain image: preload_test.sh <libwocpatch.so> <target> <work dir>
set -eu
LIB=$1 BIN=$2 W=$3
mkdir -p "$W"
fails=0
ok() { echo "ok: $*"; }
bad() { echo "FAIL: $*"; fails=$((fails + 1)); }
id=$(readelf -n "$BIN" | sed -n 's/.*Build ID: *\([0-9a-f]*\).*/\1/p')
set -- $("$BIN" dump)
mva=$2 mstock=$3; ava=$5 astock=$6
mpatched=$(printf 'patched message' | od -An -tx1 | tr -d ' \n')00
apatched=2a000000
plan() {   # plan <file> <build-id> <answer stock> [extra line]
    { echo "wocplan 1"; echo "build-id $2"
      echo "edit message $mva $mstock $mpatched"; echo "edit answer $ava $3 $apatched"
      [ -n "${4:-}" ] && echo "$4"; echo "end ${5:-2}"; } > "$1"
}
run() {   # run <plan> [args] -> stdout of the target; result in $W/result
    : > "$W/result"
    p=$1; shift
    WOC_PATCH_PLAN=$p WOC_PATCH_RESULT=$W/result LD_PRELOAD=$LIB "$BIN" "$@" 2> "$W/err"
}
stock="stock message!! 41414141"

plan "$W/p1" "$id" "$astock"
out=$(run "$W/p1")
[ "$out" = "patched message 2a
child" ] && ok "the plan's edits in .rodata and .text applied" || bad "applied: got '$out' $(cat "$W/err")"
grep -q '"applied":true,.*"edits":\["message","answer"\]' "$W/result" && ok "result: applied, both edits" || bad "result: $(cat "$W/result")"
grep -q '"pid":[1-9][0-9]*,' "$W/result" && grep -q 'applied 2 edits in memory' "$W/err" && ok "stderr says so" || bad "stderr: $(cat "$W/err")"

plan "$W/p2" 0000000000000000000000000000000000000000 "$astock"
out=$(run "$W/p2")
[ "$out" = "$stock
child" ] && [ ! -s "$W/result" ] && [ ! -s "$W/err" ] && ok "another program's plan: nothing, no result" || bad "other build: '$out' result '$(cat "$W/result")'"

plan "$W/p3" "$id" 00000000
out=$(run "$W/p3")
[ "$(echo "$out" | head -1)" = "$stock" ] && grep -q '"applied":false' "$W/result" && grep -q 'answer at .* does not read as' "$W/result" \
    && ok "one site not stock: nothing applied (the other site stays stock)" || bad "mismatch: '$out' $(cat "$W/result")"

plan "$W/p4" "$id" "$astock"; head -c -6 "$W/p4" > "$W/p4c"
out=$(run "$W/p4c")
[ "$(echo "$out" | head -1)" = "$stock" ] && [ ! -s "$W/result" ] && grep -q 'cut short\|not ended' "$W/err" && ok "a plan cut short: nothing, said on stderr, no result" || bad "cut short: $(cat "$W/result" "$W/err")"

plan "$W/p5" "$id" "$astock" "hook answer 1000 x"
out=$(run "$W/p5")
[ "$(echo "$out" | head -1)" = "$stock" ] && grep -q 'unknown line kind' "$W/err" && ok "a kind this library does not know: nothing" || bad "unknown kind: $(cat "$W/result")"

plan "$W/p6" "$id" "$astock" "" 3
out=$(run "$W/p6")
[ "$(echo "$out" | head -1)" = "$stock" ] && grep -q 'its end says 3' "$W/err" && ok "an edit count that does not match: nothing" || bad "count: $(cat "$W/result")"

{ echo "wocplan 1"; echo "build-id $id"; echo "edit far ffffff00 00 01"; echo "end 1"; } > "$W/p7"
out=$(run "$W/p7")
[ "$(echo "$out" | head -1)" = "$stock" ] && grep -q 'not in a loaded part' "$W/result" && ok "an address outside the program: nothing" || bad "outside: $(cat "$W/result")"

{ echo "wocplan 1"; echo "build-id $id"; echo "edit wrap ffffffffffffffff 0000 0101"; echo "end 1"; } > "$W/p7b"
out=$(run "$W/p7b")
[ "$(echo "$out" | head -1)" = "$stock" ] && grep -q 'address overflow' "$W/result" && ok "an address that overflows vaddr+len: nothing" || bad "overflow: $(cat "$W/result")"

out=$(WOC_PATCH_PLAN=$W/none WOC_PATCH_RESULT=$W/result LD_PRELOAD=$LIB "$BIN" 2>/dev/null)
[ "$(echo "$out" | head -1)" = "$stock" ] && ok "no plan file: stock" || bad "no plan: $out"

out=$(LD_PRELOAD=$LIB "$BIN" 2>&1)
[ "$out" = "$stock
child" ] && ok "no WOC_PATCH_PLAN: stock, silent" || bad "unarmed: $out"

# Another library's thread, started before ours (libdlt's in carplay): applied.
THR=$(dirname "$BIN")/libthread.so
: > "$W/result"
out=$(WOC_PATCH_PLAN=$W/p1 WOC_PATCH_RESULT=$W/result LD_PRELOAD="$LIB $THR" "$BIN" 2>/dev/null)
[ "$(echo "$out" | head -1)" = "patched message 2a" ] && grep -q '"applied":true,"threads":2' "$W/result" \
    && ok "a thread another library started: applied, code pages kept executable" || bad "with a thread: '$out' $(cat "$W/result")"

# The test build that aborts once it has applied: the process ends with SIGABRT
# (an armed start that crashes, which boot recovery counts).
CRASH=$(dirname "$LIB")/libwocpatch-crash.so
: > "$W/result"
WOC_PATCH_PLAN=$W/p1 WOC_PATCH_RESULT=$W/result LD_PRELOAD=$CRASH "$BIN" >/dev/null 2>&1 && rc=0 || rc=$?
[ "$rc" -eq 134 ] && grep -q '"applied":true' "$W/result" && ok "the crash test build applies, then aborts" || bad "crash build: rc $rc $(cat "$W/result")"

# The result file is never created by the library.
rm -f "$W/result"
WOC_PATCH_PLAN=$W/p1 WOC_PATCH_RESULT=$W/result LD_PRELOAD=$LIB "$BIN" >/dev/null 2>&1
[ ! -e "$W/result" ] && ok "a missing result file is not created" || bad "result created"

# A plan's redirect: once applied, a read of <from> opens <to>, by fopen,
# open and openat alike; a write opens <from> itself. Not applied (a site
# not stock), or in another program, nothing is redirected.
echo "the original" > "$W/from"; echo "the copy" > "$W/to"
plan "$W/p8" "$id" "$astock" "redirect $W/from $W/to"
out=$(run "$W/p8" read "$W/from")
[ "$out" = "patched message 2a
fopen the copy
open the copy
openat the copy
write itself" ] && grep -q '"applied":true' "$W/result" && ok "redirect: reads open the copy once applied, writes the file itself" || bad "redirect: '$out' $(cat "$W/err")"
plan "$W/p9" "$id" 00000000 "redirect $W/from $W/to"
out=$(run "$W/p9" read "$W/from")
[ "$out" = "$stock
fopen the original
open the original
openat the original
write itself" ] && grep -q '"applied":false' "$W/result" && ok "redirect: nothing redirected when the edits are not applied" || bad "redirect, not applied: '$out'"
plan "$W/p10" 0000000000000000000000000000000000000000 "$astock" "redirect $W/from $W/to"
out=$(run "$W/p10" read "$W/from")
[ "$(echo "$out" | sed -n 2p)" = "fopen the original" ] && ok "redirect: another program's plan redirects nothing" || bad "redirect, other build: '$out'"
out=$(run "$W/p8" read "$W/to")
[ "$(echo "$out" | sed -n 2p)" = "fopen the copy" ] && ok "redirect: other paths open as they are" || bad "redirect, other path: '$out'"
plan "$W/p13" "$id" "$astock" "redirect $W/from $W/missing"
out=$(run "$W/p13" read "$W/from")
[ "$out" = "patched message 2a
fopen the original
open the original
openat the original
write itself" ] && grep -q '"applied":true' "$W/result" && ok "redirect: a target that does not exist leaves the open as it is, errno too" || bad "redirect, no target: '$out'"
plan "$W/p11" "$id" "$astock" "redirect from $W/to"
out=$(run "$W/p11" read "$W/from")
[ "$(echo "$out" | sed -n 2p)" = "fopen the original" ] && grep -q 'bad redirect line' "$W/err" && ok "redirect: a relative path refuses the plan" || bad "redirect, relative: '$out' $(cat "$W/err")"

# std::ifstream, as aapd reads its configuration: redirected too. The plan
# names the test program's ELF header, unchanged, as its one edit.
IFS_BIN=$(dirname "$BIN")/ifstream
ifs_id=$(readelf -n "$IFS_BIN" | sed -n 's/.*Build ID: *\([0-9a-f]*\).*/\1/p')
{ echo "wocplan 1"; echo "build-id $ifs_id"; echo "edit header 0 7f454c46 7f454c46"; echo "redirect $W/from $W/to"; echo "end 1"; } > "$W/p12"
: > "$W/result"
out=$(WOC_PATCH_PLAN=$W/p12 WOC_PATCH_RESULT=$W/result LD_PRELOAD=$LIB "$IFS_BIN" "$W/from" 2> "$W/err")
[ "$out" = "ifstream the copy" ] && grep -q '"applied":true' "$W/result" && ok "redirect: std::ifstream reads the copy" || bad "ifstream: '$out' $(cat "$W/err" "$W/result")"

# The phone's guidance: carplay's hook against the Cinemo stand-in, aapd's
# against the vsomeip stand-in, each only in the plan's program and only
# with the socket and hook named.
D=$(dirname "$BIN")
GUIDE=$D/guide SOMEIP=$D/someip SOCK=$W/guide.sock
gplan() {   # gplan <file> <program>: a plan for that program, its ELF header unchanged
    { echo "wocplan 1"; echo "build-id $(readelf -n "$2" | sed -n 's/.*Build ID: *\([0-9a-f]*\).*/\1/p')"
      echo "edit header 0 7f454c46 7f454c46"; echo "end 1"; } > "$1"
}
gplan "$W/pg" "$GUIDE"; gplan "$W/ps" "$SOMEIP"
grun() {   # grun <plan> <hook> <program> [args]
    p=$1 h=$2 b=$3; shift 3
    : > "$W/result"
    WOC_PATCH_PLAN=$p WOC_PATCH_RESULT=$W/result WOC_GUIDANCE_SOCKET=$SOCK WOC_GUIDANCE_HOOK=$h LD_PRELOAD=$LIB "$b" "$@" 2> "$W/err"
}
out=$(grun "$W/pg" cinemo "$GUIDE")
[ "$(echo "$out" | sed -n 1,2p)" = "open 59 update 1 maneuver 6 lane 1
session hooked guidance hooked" ] && ok "CarPlay: Open and every callback still run, their results passed back" || bad "carplay hook: '$out' $(cat "$W/err")"
[ "$(echo "$out" | grep -c '^maneuver ')" -eq 6 ] && echo "$out" | grep -q '^maneuver 7 type 30 road Rotunda dist 800 exit 90$' \
    && echo "$out" | grep -q '^maneuver 8 type 12 road  dist 50 exit -$' && ok "CarPlay: six manoeuvres sent, each as the SDK passed it" || bad "manoeuvres: '$out'"
echo "$out" | grep -q '^update state 1 dist 300 units 2 road Rua Atual list 3,4,5,6,7,8$' && ok "CarPlay: the update with the current list" || bad "update: '$out'"
grep -q 'guidance hook cinemo to' "$W/err" && ok "CarPlay: stderr names the hook" || bad "stderr: $(cat "$W/err")"
out=$(grun "$W/pg" cinemo "$GUIDE" twice)
[ "$(echo "$out" | grep '^open' | sed -n 2p)" = "open 59 update 2 maneuver 12 lane 2" ] && [ "$(echo "$out" | grep -c '^update ')" -eq 2 ] \
    && ok "CarPlay: a second session hooked as well, the vtable copies reused" || bad "second session: '$out'"
export WOC_TEST_SESSION=other
out=$(grun "$W/pg" cinemo "$GUIDE")
unset WOC_TEST_SESSION
[ "$out" = "open 59 update 1 maneuver 6 lane 1
session stock guidance stock" ] && ok "CarPlay: a session whose class is not an ICinemoIAP, nothing hooked, nothing sent" || bad "other session: '$out' $(cat "$W/err")"
out=$(grun "$W/pg" cinemo "$GUIDE" other)
[ "$out" = "open 59 update 1 maneuver 6 lane 1
session hooked guidance stock" ] && ok "CarPlay: a route guidance object whose class is not an ICinemoIAPRouteGuidance, not hooked, nothing sent" || bad "other guidance: '$out' $(cat "$W/err")"
out=$(grun "$W/pg" cinemo "$GUIDE" bad)
long=$(i=0; while [ $i -lt 127 ]; do printf '\303\251'; i=$((i + 1)); done)
first64=$(i=0; while [ $i -lt 64 ]; do [ $i -gt 0 ] && printf ','; printf '%d' $i; i=$((i + 1)); done)
[ "$(echo "$out" | sed -n '/^bad /,$p')" = "bad update 14 maneuver 12
maneuver 3 type 2 road Fim dist 120 exit -
maneuver 4 type 2 road $long dist 120 exit -
maneuver 5 type 54 road Rua Um dist 120 exit -
maneuver 6 type 2 road Rua Um dist 120 exit - angles 16
update state 1 dist 300 units 2 road Rua Atual list $first64
update state 1 dist 300 units 2 road Rua Atual list 3,9
update state 1 dist 300 units 2 road Rua Atual list 3,4,5,6,7,8" ] \
    && ok "CarPlay: unreadable structs, strings and lists, values out of range and strings not UTF-8 sent nothing; carplay's callbacks still ran; the good ones went out, lists cut to their caps, any type and index as sent" \
    || bad "bad structs: '$out' $(cat "$W/err")"
with=$(grun "$W/pg" cinemo "$GUIDE" bench 2000 | grep '^bench')
without=$(WOC_GUIDANCE_SOCKET=$SOCK "$GUIDE" bench 2000 | grep '^bench')
echo "info: CarPlay callback, hooked: $with; stock: $without (ns)"
out=$(WOC_GUIDANCE_SOCKET=$SOCK WOC_GUIDANCE_HOOK=cinemo LD_PRELOAD=$LIB "$GUIDE" 2>&1)
[ "$out" = "open 59 update 1 maneuver 6 lane 1
session stock guidance stock" ] && ok "CarPlay: no plan, nothing hooked, nothing sent" || bad "unarmed: '$out'"
gplan "$W/po" "$BIN"
out=$(grun "$W/po" cinemo "$GUIDE")
[ "$out" = "open 59 update 1 maneuver 6 lane 1
session stock guidance stock" ] && ok "CarPlay: another program's plan, nothing hooked" || bad "other plan: '$out'"
: > "$W/result"
out=$(WOC_PATCH_PLAN=$W/pg WOC_PATCH_RESULT=$W/result LD_PRELOAD=$LIB "$GUIDE" 2>&1 | grep -v 'applied 1 edits')
[ "$out" = "open 59 update 1 maneuver 6 lane 1
session stock guidance stock" ] && ok "CarPlay: the plan applied but no hook named, nothing hooked" || bad "no hook named: '$out'"
out=$(grun "$W/pg" someip "$GUIDE")
[ "$(echo "$out" | sed -n 2p)" = "session stock guidance stock" ] && ok "CarPlay: aapd's hook named, carplay's not taken" || bad "other hook: '$out'"
out=$(: > "$W/result"; WOC_PATCH_PLAN=$W/pg WOC_PATCH_RESULT=$W/result WOC_GUIDANCE_SOCKET=$W/nobody.sock WOC_GUIDANCE_HOOK=cinemo LD_PRELOAD=$LIB "$GUIDE" 2>/dev/null)
[ "$(echo "$out" | sed -n 1,2p)" = "open 59 update 1 maneuver 6 lane 1
session hooked guidance hooked" ] && ok "CarPlay: nobody listening, carplay runs on" || bad "no listener: '$out'"
out=$(grun "$W/ps" someip "$SOMEIP")
[ "$out" = "sent fb35 13 300
sent 1234 13 300
sent fb35 12 4
sent fb35 9 8
someip method 13 version 1 bytes 300 00..2b
someip method 9 version 1 bytes 8 00..01
use count 1" ] && ok "aapd: every message sent, 0xFB35's events and guidance state passed on, the payload's references given back" || bad "someip hook: '$out' $(cat "$W/err")"
out=$(grun "$W/ps" cinemo "$SOMEIP")
[ "$(echo "$out" | grep -c '^someip')" -eq 0 ] && [ "$(echo "$out" | grep -c '^sent')" -eq 4 ] && ok "aapd: carplay's hook named, nothing passed on" || bad "someip, other hook: '$out'"
out=$(WOC_GUIDANCE_SOCKET=$SOCK WOC_GUIDANCE_HOOK=someip LD_PRELOAD=$LIB "$SOMEIP" 2>&1)
[ "$(echo "$out" | grep -c '^someip')" -eq 0 ] && [ "$(echo "$out" | grep -c '^sent')" -eq 4 ] && ok "aapd: no plan, nothing passed on" || bad "someip unarmed: '$out'"

# Android Auto's receive buffer: in a program whose plan redirects
# /etc/aapd.conf, the first SO_RCVBUF of exactly 16384 on each connected TCP
# socket is skipped; every later call on it, and every other socket, passes.
armed="accepted 16384 kept
accepted 16384 set
accepted 65536 set
accepted 16384 set
reconnect 16384 kept
reconnect 16384 set
other-first 40000 set
other-first 16384 set
smaller 8192 set
listener 16384 set
unconnected 16384 set
udp 16384 set
udp-connected 16384 set
unix 16384 set
after-others 16384 kept"
passed=$(echo "$armed" | sed 's/ kept$/ set/')
plan "$W/p14" "$id" "$astock" "redirect /etc/aapd.conf $W/to"
out=$(run "$W/p14" sock)
[ "$out" = "patched message 2a
$armed" ] && ok "aapd: the first SO_RCVBUF 16384 of each connection skipped, later calls and other sockets passed, errno kept" || bad "aapd sock: '$out' $(cat "$W/err")"
out=$(WOC_GUIDANCE_HOOK=someip run "$W/p14" sock)
[ "$out" = "patched message 2a
$armed" ] && ok "aapd with its guidance hook: the same" || bad "aapd sock, someip: '$out' $(cat "$W/err")"
: > "$W/result"
out=$(WOC_PATCH_PLAN=$W/p14 WOC_PATCH_RESULT=$W/result LD_PRELOAD="$LIB $(dirname "$BIN")/libfstatfail.so" "$BIN" sock-fstat 2> "$W/err")
[ "$out" = "patched message 2a
fstat-fails 16384 set
then 16384 set
then 16384 set
reconnect 16384 kept" ] && ok "aapd: a socket fstat fails on passes, its next calls too, the next connection skipped again" || bad "aapd sock, fstat fails: '$out' $(cat "$W/err")"
out=$(WOC_GUIDANCE_HOOK=someip run "$W/p1" sock)
[ "$out" = "patched message 2a
$passed" ] && ok "a plan without the aapd.conf redirect, aapd's hook named: every SO_RCVBUF passed" || bad "someip, no redirect: '$out' $(cat "$W/err")"
out=$(WOC_GUIDANCE_HOOK=cinemo run "$W/p1" sock)
[ "$out" = "patched message 2a
$passed" ] && ok "carplay: every SO_RCVBUF passed" || bad "carplay sock: '$out' $(cat "$W/err")"
plan "$W/p15" "$id" 00000000 "redirect /etc/aapd.conf $W/to"
out=$(run "$W/p15" sock)
[ "$out" = "$stock
$passed" ] && grep -q '"applied":false' "$W/result" && ok "aapd plan not applied: every SO_RCVBUF passed" || bad "unapplied sock: '$out' $(cat "$W/err")"
out=$(LD_PRELOAD=$LIB "$BIN" sock 2>/dev/null)
[ "$out" = "$stock
$passed" ] && ok "no plan: every SO_RCVBUF passed" || bad "unarmed sock: '$out'"
out=$("$BIN" sock)
[ "$out" = "$stock
$passed" ] && ok "the test program alone: every SO_RCVBUF set" || bad "no library: '$out'"

# This fork's phone turn card: carplay's CarPlay object against the Cinemo
# stand-in (pc.c), the request in carplay.phonecard next to the result file.
PC=$D/pc PCREQ=$W/carplay.phonecard
gplan "$W/pp" "$PC"
prun() {   # prun <hook> [args]: pc with its plan applied, the result file named as carplay's
    h=$1; shift
    : > "$W/carplay.result"
    WOC_PATCH_PLAN=$W/pp WOC_PATCH_RESULT=$W/carplay.result WOC_GUIDANCE_SOCKET=$SOCK WOC_GUIDANCE_HOOK=$h LD_PRELOAD=$LIB "$PC" "$@" 2> "$W/err"
}
CL=dd44b566-fa53-4893-b573-b6344b262958 MN=9a1c5c6e-0000-4000-8000-000000000001
PHONE_URL='maps:/car/instrumentcluster?showETA=yes&maneuverLayout=topaligned'
COMPACT_URL='maps:/car/instrumentcluster?showETA=no&maneuverLayout=topaligned'
SAFES='504x440+286+0 400x328+338+0'
mainline="info $MN 1920x720+0+0 areas 1: none"
own="$mainline
info $CL 1088x480+0+0 areas 2: 8x368+534+72/1 none
set info 0"
map="showui maps:/car/instrumentcluster/map $CL
show ui 0
kept yes"
asked() {   # asked <card>: the info and ShowUI of a session that starts with that card
    case $1 in
    off) echo "$mainline
info $CL 1088x480+0+0 areas 4: 8x368+534+72/1 504x440+286+0/1 400x328+338+0/1 none
set info 0
$map" ;;
    phone) echo "$mainline
info $CL 1088x480+0+0 areas 4: 504x440+286+0/1 8x368+534+72/1 400x328+338+0/1 none
set info 0
showui $PHONE_URL $CL
show ui 0
kept yes" ;;
    compact) echo "$mainline
info $CL 1088x480+0+0 areas 4: 400x328+338+0/1 8x368+534+72/1 504x440+286+0/1 none
set info 0
showui $COMPACT_URL $CL
show ui 0
kept yes" ;;
    esac
}
rm -f "$PCREQ"
out=$(prun cinemo)
[ "$out" = "carplay hooked
$own
$map" ] && grep -q "phone card: carplay's CinemoCarPlay taken" "$W/err" && ok "phone card: no request, carplay's info and URL go as they are" || bad "no request: '$out' $(cat "$W/err")"
for card in off phone compact; do
    echo "phonecard $CL $card $SAFES" > "$PCREQ"
    out=$(prun cinemo)
    [ "$out" = "carplay hooked
$(asked $card)" ] && grep -q "display $CL gets 4 view areas, the $card card's first (safe area $(echo "$out" | sed -n 3p | cut -d' ' -f6 | cut -d/ -f1); carplay's 8x368+534+72), SetInitialInfoResponse 0" "$W/err" \
        && ok "phone card: '$card' asked for, the session starts with its view area first, the others after, its URL; carplay's info put back" \
        || bad "request $card: '$out' $(cat "$W/err")"
done
echo "phonecard $CL phone $SAFES" > "$PCREQ"
out=$(prun cinemo twice "$PCREQ")
[ "$out" = "carplay hooked
$(asked phone)
$own
$map" ] && ok "phone card: the request gone, the next session as carplay has it" || bad "twice: '$out' $(cat "$W/err")"
out=$(prun cinemo main)
[ "$(echo "$out" | sed -n 5p)" = "showui maps:/car/instrumentcluster/map $MN" ] && ok "phone card: a ShowUI on another display goes as it is" || bad "main: '$out'"
for req in "phonecard $CL phone 504x440+286+0" "phonecard $CL phone $SAFES more" "phonecard $CL top $SAFES" \
    "phonecard $CL phone 504x440+286 400x328+338+0" "phonecard $CL $SAFES" "other $CL phone $SAFES"; do
    echo "$req" > "$PCREQ"
    out=$(prun cinemo)
    [ "$out" = "carplay hooked
$own
$map" ] && grep -q 'phone card: .*carplay.phonecard' "$W/err" && ok "phone card: '$req' refused and said, nothing changed" || bad "bad request '$req': '$out' $(cat "$W/err")"
done
echo "phonecard 00000000-0000-0000-0000-000000000000 phone $SAFES" > "$PCREQ"
out=$(prun cinemo)
[ "$out" = "carplay hooked
$own
$map" ] && grep -q 'no display 00000000-0000-0000-0000-000000000000' "$W/err" && ok "phone card: a display carplay does not have, nothing changed" || bad "other display: '$out' $(cat "$W/err")"
echo "phonecard $CL phone 504x440+286+0 400x328+700+100" > "$PCREQ"
out=$(prun cinemo)
[ "$out" = "carplay hooked
$own
$map" ] && grep -q 'does not fit' "$W/err" && ! grep -q 'no display' "$W/err" && ok "phone card: a safe area past the view area, nothing changed" || bad "too big: '$out' $(cat "$W/err")"

# Switches while the session runs, by the library's thread.
echo "phonecard $CL off $SAFES" > "$PCREQ"
out=$(prun cinemo switch "$PCREQ" "phonecard $CL phone $SAFES" 2000)
[ "$out" = "carplay hooked
$(asked off)
update $CL 0 1 adjacent 0,2,3
stopui $CL
showui $PHONE_URL $CL
keyframe $CL
showui $PHONE_URL $CL
show ui 0
report 0 0
report 1 1" ] && grep -q 'phone card: calling StopUI' "$W/err" && grep -q 'the session has the phone card, the phone card is asked for' "$W/err" \
    && ok "phone card: off to phone mid-session: its view area, the cluster's UI down and up again with its URL, carplay's next ShowUI too; reported" \
    || bad "switch off to phone: '$out' $(cat "$W/err")"
echo "phonecard $CL phone $SAFES" > "$PCREQ"
out=$(prun cinemo switch "$PCREQ" "phonecard $CL compact $SAFES" 2000)
[ "$out" = "carplay hooked
$(asked phone)
update $CL 0 2 adjacent 0,1,3
stopui $CL
showui $COMPACT_URL $CL
keyframe $CL
showui $COMPACT_URL $CL
show ui 0
report 1 1
report 2 2" ] && ok "phone card: phone to compact mid-session, without the arrival time" || bad "switch phone to compact: '$out' $(cat "$W/err")"
echo "phonecard $CL phone $SAFES" > "$PCREQ"
out=$(prun cinemo switch "$PCREQ" "phonecard $CL off $SAFES" 2000)
[ "$out" = "carplay hooked
$(asked phone)
update $CL 0 1 adjacent 0,2,3
stopui $CL
showui maps:/car/instrumentcluster/map $CL
keyframe $CL
showui maps:/car/instrumentcluster/map $CL
show ui 0
report 1 1
report 0 0" ] && ok "phone card: phone to off mid-session, the map alone again" || bad "switch phone to off: '$out' $(cat "$W/err")"
echo "phonecard $CL off $SAFES" > "$PCREQ"
export WOC_TEST_UPDATE=nosession
out=$(prun cinemo switch "$PCREQ" "phonecard $CL phone $SAFES" 4000)
unset WOC_TEST_UPDATE
[ "$(echo "$out" | grep -c "^update $CL 0 1 adjacent 0,2,3\$")" -eq 10 ] && ! echo "$out" | grep -q '^stopui' \
    && [ "$(echo "$out" | grep '^report' | tr '\n' ' ')" = "report 0 0 report 1 1 " ] && grep -q 'no session: the next one starts with the phone card' "$W/err" \
    && ok "phone card: no session to switch, tried 10 times, the next session's; nothing to reconnect" || bad "no session: '$out' $(cat "$W/err")"
echo "phonecard $CL off $SAFES" > "$PCREQ"
export WOC_TEST_UPDATE=refuse
out=$(prun cinemo switch "$PCREQ" "phonecard $CL phone $SAFES" 4000)
unset WOC_TEST_UPDATE
[ "$(echo "$out" | grep -c "^update $CL")" -eq 10 ] && ! echo "$out" | grep -q '^stopui' && echo "$out" | grep -q "^showui maps:/car/instrumentcluster/map $CL\$" \
    && [ "$(echo "$out" | grep '^report' | tr '\n' ' ')" = "report 0 0 report 0 1 " ] && grep -q 'the phone must connect again for it' "$W/err" \
    && ok "phone card: a switch the phone refuses, the session keeps its card, reconnecting asked for" || bad "refused: '$out' $(cat "$W/err")"
rm -f "$PCREQ"
out=$(prun cinemo switch "$PCREQ" "phonecard $CL phone $SAFES" 1500)
[ "$out" = "carplay hooked
$own
$map
showui maps:/car/instrumentcluster/map $CL
show ui 0
report 0 1" ] && ok "phone card: a session whose info had no request cannot switch: nothing called, reconnecting asked for" || bad "no areas: '$out' $(cat "$W/err")"
echo "phonecard $CL phone $SAFES" > "$PCREQ"
export WOC_TEST_CARPLAY=other
out=$(prun cinemo)
unset WOC_TEST_CARPLAY
[ "$out" = "carplay stock
$own
$map" ] && grep -q 'phone card off' "$W/err" && ok "phone card: an object that is not an ICinemoCarPlay, not taken" || bad "other class: '$out' $(cat "$W/err")"
out=$(prun someip)
[ "$(echo "$out" | sed -n 1p)" = "carplay stock" ] && ok "phone card: aapd's hook named, not taken" || bad "someip: '$out'"
out=$(WOC_GUIDANCE_SOCKET=$SOCK WOC_GUIDANCE_HOOK=cinemo WOC_PATCH_RESULT=$W/carplay.result LD_PRELOAD=$LIB "$PC" 2>&1)
[ "$out" = "carplay stock
$own
$map" ] && ok "phone card: no plan, not taken" || bad "unarmed: '$out'"
rm -f "$PCREQ"

# Only the linker's own symbols (_init, _fini, the section bounds), the
# open functions the redirects take, setsockopt, the two guidance hooks and CinemoCreateCarPlay.
OPENS='open|open64|openat|openat64|__open_2|__open64_2|__openat_2|__openat64_2|fopen|fopen64|freopen|freopen64'
SOCKS='setsockopt'
HOOKS='CinemoCreateIAP|CinemoCreateCarPlay|_ZN10vsomeip_v316application_impl4sendESt10shared_ptrINS_7messageEE'
nm -D --defined-only "$LIB" | grep -v -E " (__bss_start|_edata|_end|_init|_fini|$OPENS|$SOCKS|$HOOKS)\$" | grep -q . && bad "exports: $(nm -D --defined-only "$LIB")" || ok "exports the open functions, setsockopt and the hooks only"
[ "$(nm -D --defined-only "$LIB" | grep -c -E " T ($HOOKS)\$")" -eq 3 ] && ok "exports the three hooks" || bad "hooks: $(nm -D --defined-only "$LIB")"
[ "$(nm -D --defined-only "$LIB" | grep -c -E " T ($SOCKS)\$")" -eq 1 ] && ok "exports setsockopt" || bad "setsockopt: $(nm -D --defined-only "$LIB")"
[ "$(nm -D --defined-only "$LIB" | grep -c -E " T ($OPENS)\$")" -eq 12 ] && ok "exports each open function" || bad "open functions: $(nm -D --defined-only "$LIB")"
[ $fails -eq 0 ] && echo "preload_test: all passed" || { echo "preload_test: $fails failed"; exit 1; }
