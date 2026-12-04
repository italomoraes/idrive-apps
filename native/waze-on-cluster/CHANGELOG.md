# Changelog

## Unreleased

## 0.14.32

**This fork, a test:** the view areas test gives Cinemo's `UpdateViewArea`
every other area as adjacent. 0.14.31 gave it none, and the phone ended
the CarPlay session at once; whether a list keeps it is what this tries.

## 0.14.31

**This fork, a test:** the view areas test no longer makes CarPlay crash,
and the head unit restart, when an area is asked for: it now gives
Cinemo's `UpdateViewArea` all its arguments, with no adjacent areas. Up to
0.14.30 it left out the last two, the count and list of adjacent areas,
which Cinemo then read from whatever was left in place.

## 0.14.30

**This fork, a test:** the address test (0.14.29) no longer takes over
CarPlay's own `ShowUI`: with it, CarPlay hung at the first session on a
lock of Cinemo's until the watchdog aborted it and the head unit restarted. Each call
the test makes to Cinemo is logged before it is made.

## 0.14.29

**This fork, a test:** the address test. `{"cmd":"view-area"}` may also
carry `"url":"eta"`, `"map"` or `"phone"`: after the area, CarPlay sends
the phone that cluster address again (Cinemo's `ShowUI`, then
`ForceKeyframe`), with no restart, to find out whether the turn card
choices can switch without one (PATCH.md, "The address test").

## 0.14.28

**This fork, a test:** the view areas test (0.14.27) now restarts CarPlay
when it is turned on or off even when the turn card was already the
phone's with the same safe area. 0.14.27 skipped that restart, because the
patch's bytes were the same, so the test never ran.

## 0.14.27

**This fork, a test:** the cluster's view areas, switched without a CarPlay
restart. The phone card test takes `areas`
(`{"cmd":"phone-card","value":"areas"}`): the phone's own turn card at the
top, with 504x440 at 286,0, and CarPlay's plan with a `viewareas` line, so
the cluster display offers the phone two more view areas, each with its
own safe area (400x328 at 338,0 and the default 504x368 at 286,72); CarPlay
restarts that once, where the tool may. `{"cmd":"view-area","value":0|1|2}`
then asks CarPlay for one of them while it runs (`libwocpatch.so`, which
now also takes Cinemo's `CinemoCreateCarPlay` in carplay, PATCH.md "The
view areas test"). Whether the phone takes the change on the cluster is
what the test is for. Nothing changes until an app asks for it.

## 0.14.26

Robert's releases up to 0.14.25, brought into this fork, with this fork's own changes, which it released as 0.14.13 to 0.14.19 (numbers Robert's releases also use, for other changes):

**This fork, 0.14.19:** The phone's own turn card sits at the top of the cluster map, out of the
way of the map's middle: CarPlay's patch advertises safe areas that start
at the top of the map for the turn card's phone (504x440 at 286,0, the
arrival time where it was) and phone-compact (400x328 at 338,0, the
arrival time just below the car's arrow).

**This fork, 0.14.18:** The turn card has a fifth choice, phone-compact: the phone's own turn card,
smaller. CarPlay's patch asks the phone for it as for phone, with a smaller
safe area (400x320 at 338,72), where the phone draws it on one line: the
arrow and the distance, without the road.

**This fork, 0.14.17:** The phone card test takes a safe area with `top`
(`{"cmd":"phone-card","value":"top","safe":"WxH+X+Y"}`), to try a smaller
phone turn card: at the top of the map, the phone makes its card as wide as
the safe area and 41 % of its height. The patch helper's status reports it
as `phoneCardSafe`.

**This fork, 0.14.16:** The turn card has a fourth choice, phone: none of ours over the map, and
CarPlay's patch asks the phone for its own turn card at the top of the map,
which it draws for any navigation app, Waze included (the ShowUI URL with
`maneuverLayout=topaligned`). A CarPlay build without room for that URL
asks for the arrival-time card instead. A change of the app's Turn card
ends the phone card test.

**This fork, 0.14.15:** A test of the phone's own turn card on the cluster map, which the phone
draws for any navigation app, Waze included, where it finds room for it: an
app's `{"cmd":"phone-card"}` to the patch helper asks for it at the top of
the map (`top`), gives it a safe area as tall as the map (`tall`), or ends
the test (`off`). CarPlay reconnects with it where the tool may restart it.
Nothing changes until an app asks for it.

**This fork, 0.14.14:** A change of the app's Turn card reconnects CarPlay at once where the tool
may restart it, as CarPlay's Patch button does, so the phone's own turn
card follows it straight away; elsewhere it still follows at CarPlay's next
start.

**This fork, 0.14.13:** This fork's 0.14.10 together with 0.14.11 and 0.14.12.

While the turn card shows, CarPlay's patch asks the phone for the map
alone, so Apple Maps does not draw its own turn card, nor its arrival-time
card, below ours. A change of the app's Turn card takes effect at CarPlay's
next start; nothing restarts for it.
The HUD map fits the F Series HUD (480x240) once the cluster renderer finds it: the map is placed again for the HUD size the renderer reports when it reconnects.

## 0.14.25


When the car's clock is behind the time the deploy tool last wrote the head unit's restart list (the clock was set back, or reset by a battery disconnect), CarPlay starts again after a crash, and Android Auto after it ends, instead of staying off until the next start.

## 0.14.24


On cold starts where the head unit's wall clock is set a few seconds into boot, boot recovery waits briefly for the clock before counting the previous start and arming the patch, so normal parked stops with no shutdown record stay recognised and do not remove a working CarPlay or Android Auto patch.

## 0.14.23


The cluster and HUD map flush late paced frames and idle frames on time on iDrive 7 instead of waiting for the next packet to arrive.

## 0.14.22


Maps on the cluster and HUD use less CPU, memory, and flash wear while streaming and idling, with faster HUD and hosted-map scaling, smaller installed binaries, and fixes for mismatched-size frames, hosted-map scaling warnings, and Save logs memory spikes.

## 0.14.21


The cluster and HUD map update with lower latency and less CPU and flash wear, and installing or updating patches runs faster and handles clock jumps more reliably.

## 0.14.20


Android Auto reads the copy of aapd.conf with the cluster geometry in
place of `/etc/aapd.conf` without a change to aapd's code, so an aapd
build whose path to that file looks different is no longer refused.
Android Auto is refused only where a part the map needs is not found;
an aapd build whose place to ask for the map again on reconnect is in a
form the patch does not know is patched without it. A downgrade to an
earlier release leaves Android Auto as it ships until that release plans
its own patch.

## 0.14.19


A car whose cluster coding cannot be read is patched as a car coded 7,
on trial. A car coded otherwise is not patched and its Status says why:
on a cluster coded 9 or 10 CarPlay and Android Auto show the map
themselves (`Built in`; an earlier patch of ours goes back so theirs
takes over), a car coded 0 has no cluster display, and on any other
cluster the map's slot, made for the one coded 7, does not fit. A patch
made for another coding than the car now reads is planned again at the
next head-unit start, and on such a car it goes. After a car software
update replaces CarPlay or aapd, they run as they ship until the next
install or Patch, which drops an earlier release's backup of the
replaced build and patches the new one.

Android Auto is patched on aapd builds without the place where the map
is asked for as the phone sets the cluster display up. There, the map
does not come back after the phone reconnects until a route starts it.

## 0.14.18


On a car not coded for the CarPlay cluster map, a map patch that CarPlay's
Patch button applied with a release before 0.11.0 stays on after updating;
it showed `Not supported on this car` until Patch was pressed again.

A patch stays on when the head unit goes off with no shutdown record (a
power cut, or a switch-off whose record was lost) and stays off 3 minutes
or more, also after a short drive; a patch that keeps the head unit
restarting is still removed. Save logs includes a log of how
each head-unit start was counted, kept across restarts.

## 0.14.17


While the map is not seen (the cluster showing other content in its
slot or the slot locked, the HUD giving way to BMW's lists, or the app
hosting it hiding it, also a cluster theme on a page without the map),
the head unit makes one map picture a second instead of one for every
frame and sends none, and the HUD map is not scaled. The phone's stream is
still decoded, so the map is back with its newest picture the moment it
is seen again; with the cluster-render released with it, that picture is
the first one the cluster draws.

## 0.14.16


A map setting the app saves for one driver profile goes into that
profile's settings only; one made for another driver than the one in use
is not saved. While any driver has own settings, a map setting from an
earlier Maps on cluster is not saved either: update the app. Settings
saved by earlier versions stay as they are.

## 0.14.15


The map service runs in the head unit's slice for standard services, level
with the HMI.

## 0.14.14


Android Auto: Patch, Remove patch, Zoom and the turn card take effect at
the next head-unit start (**Restart head unit**), so Android Auto's
touchscreen and iDrive controller keep working after them. Several can be
changed before that restart; changing one back to what already runs leaves
nothing waiting.

## 0.14.13


The patch and recovery services run in the head unit's slice for standard
services, and the journal keeper in its slice for background work, so none
of them takes CPU time ahead of the HMI.

## 0.14.12


The tests build with the cluster renderer's iDrive 7 log-level handling
left out, as the map feed test does not use it. Nothing changes on the car.

## 0.14.11


The map's frames go to the cluster renderer through shared memory where
the renderer takes them, which takes less CPU for each frame. The receive
and decode threads wait without waking while no stream comes.

## 0.14.10


The tests run at once: `make test` takes about a minute and a half instead
of about 18, with the same checks. Nothing changes on the car.

## 0.14.9


Building from source retries a failed package download and shows its
error.

## 0.14.8


The tests remove their temporary files and stop the processes they start
however a run ends, also when it fails or is interrupted.

## 0.14.7


CarPlay's cluster map works on cars where removing or updating
another CarPlay safe-area tool left `Changed by another tool`; restart the
head unit after updating.

## 0.14.6


Uses about 10 MB less of the head unit's memory: the diagnostic DLT
capture now runs inside the patch service instead of a service of its own.
Boot recovery and the journal keeper stay separate.

## 0.14.5


A cluster theme app that draws with layers only can show the map inside its
theme, under its frame and readouts, with a cluster-render release after 0.8.1. The
map goes back to its own place when the theme hides, ends it or exits.
The map's layer says it is the hosted map, so the theme's frame stays over
it. A host whose place the map cannot be drawn in leaves the map in its
own place. Nothing else changes.

## 0.14.4


The rollback and Android Auto tests pass when run side by side or on a busy
machine, and the rollback test also checks this version as the release it
becomes.

## 0.14.3


The patch checks the places it edits, not the whole file: a carplay or
aapd of a known version whose file differs only elsewhere, as on another
firmware image, gets the cluster map like any other. Save logs shows which
part of such a file differs.
A patch you removed with Remove patch stays removed after a car software
update too, until you press Patch. A version whose patch fails its own
check is not tried again at each head-unit start.

## 0.14.2


Installing or updating turns the CarPlay and Android Auto map patches on
by itself for every car software version it can check, with no Patch press
and no more `Untested version`; a version new to your car is removed again
by itself if the head unit then fails to start. A patch you removed stays
removed.

## 0.14.1


The Wi-Fi band test waits for each sample to finish, so it passes on a
busy machine too.

## 0.14.0


Android Auto: the cluster map starts at every connection, also after you
leave the car and get back in, without a route planned.

## 0.13.0


Android Auto's cluster map patch is applied in aapd's memory each time it
starts, as CarPlay's is: `/usr/bin/aapd` and `/etc/aapd.conf` stay as they
ship. Updating from an earlier version puts the original files back and
keeps the map, your zoom and turn-card settings included.

## 0.12.1


The rollback tests treat 0.11.0 and later as releases that patch CarPlay in
memory.
A map shown inside another app's scene on the cluster appears as soon as
its picture is ready, including when that app shows it again while the map
is still.

## 0.12.0


While another app's content on the cluster asks for upload bandwidth
(cluster-render's `others_fps`), the map runs at the lower frame rate it
asks for and makes no more pictures than that, and goes back to its own
rate when that app hides its content or exits.

## 0.11.0


CarPlay's cluster map patch is applied in CarPlay's memory each time it
starts, and `/usr/bin/carplay` stays as it ships: no write of the system
partition to patch, remove or recover it. Updating from an earlier version
puts the original file back and keeps the map, with at most one head-unit
restart; where CarPlay already runs the earlier patch, none.

## 0.10.12


The diagnostic journal is kept in memory and written to storage only around
failures and at shutdown, which greatly reduces writes to the head unit's
storage.

