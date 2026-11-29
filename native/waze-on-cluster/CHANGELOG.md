# Changelog

## Unreleased

## 0.14.19

The phone's own turn card sits at the top of the cluster map, out of the
way of the map's middle: CarPlay's patch advertises safe areas that start
at the top of the map for the turn card's phone (504x440 at 286,0, the
arrival time where it was) and phone-compact (400x328 at 338,0, the
arrival time just below the car's arrow).

## 0.14.18

The turn card has a fifth choice, phone-compact: the phone's own turn card,
smaller. CarPlay's patch asks the phone for it as for phone, with a smaller
safe area (400x320 at 338,72), where the phone draws it on one line: the
arrow and the distance, without the road.

## 0.14.17

The phone card test takes a safe area with `top`
(`{"cmd":"phone-card","value":"top","safe":"WxH+X+Y"}`), to try a smaller
phone turn card: at the top of the map, the phone makes its card as wide as
the safe area and 41 % of its height. The patch helper's status reports it
as `phoneCardSafe`.

## 0.14.16

The turn card has a fourth choice, phone: none of ours over the map, and
CarPlay's patch asks the phone for its own turn card at the top of the map,
which it draws for any navigation app, Waze included (the ShowUI URL with
`maneuverLayout=topaligned`). A CarPlay build without room for that URL
asks for the arrival-time card instead. A change of the app's Turn card
ends the phone card test.

## 0.14.15

A test of the phone's own turn card on the cluster map, which the phone
draws for any navigation app, Waze included, where it finds room for it: an
app's `{"cmd":"phone-card"}` to the patch helper asks for it at the top of
the map (`top`), gives it a safe area as tall as the map (`tall`), or ends
the test (`off`). CarPlay reconnects with it where the tool may restart it.
Nothing changes until an app asks for it.

## 0.14.14

A change of the app's Turn card reconnects CarPlay at once where the tool
may restart it, as CarPlay's Patch button does, so the phone's own turn
card follows it straight away; elsewhere it still follows at CarPlay's next
start.

## 0.14.13

This fork's 0.14.10 together with 0.14.11 and 0.14.12.

While the turn card shows, CarPlay's patch asks the phone for the map
alone, so Apple Maps does not draw its own turn card, nor its arrival-time
card, below ours. A change of the app's Turn card takes effect at CarPlay's
next start; nothing restarts for it.

## 0.14.12

The tests build with the cluster renderer's iDrive 7 log-level handling
left out, as the map feed test does not use it. Nothing changes on the car.

## 0.14.11

The map's frames go to the cluster renderer through shared memory where
the renderer takes them, which takes less CPU for each frame. The receive
and decode threads wait without waking while no stream comes.

## 0.14.10

This fork's turn card (0.10.13 and 0.11.1 to 0.11.4) together with
0.12.0 to 0.14.9.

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

## 0.11.4

While the navigation guides, the turn card keeps a route's first
instruction ("towards …") until the first turn comes, as CarPlay does,
where the navigation's own box shows nothing until that turn is near, and
it no longer blinks off when the navigation recalculates. The card goes
when the navigation stops guiding.

## 0.11.3

The app's example leaves the turn card after 12 seconds, even when the
app's own end does not come (its page in the background, as with CarPlay
on the whole screen), so the navigation's manoeuvres show again. A U-turn
shows as a U-turn instead of a plain mark. The card at the top sits higher,
near the top of the map, and the one below the arrow is a single line,
under the street name the phone writes there instead of over it.

## 0.11.2

0.11.1 did not start: its settings file turns on the navigation's
manoeuvres with a setting the program did not know, so it stopped at once
and the Store kept the version before. The program knows the setting now,
and a test loads the shipped settings the way the program does.

The turn card also shows roundabouts, with the exit to take, and forks
(keep left or right), and distances in kilometres. Two names the
navigation gives together, such as two towns a road leads to, have a dot
between them.

## 0.11.1

The turn card shows the navigation's next manoeuvre while it guides,
CarPlay's guidance included, instead of only the app's example: each turn
with its direction, and the destination with its side. Manoeuvres not
recognised yet (roundabouts, forks, ferries) show a plain mark with the
distance and the road. The card's lower position now sits below the
position arrow instead of over it. Its text is smooth and keeps accents,
and its arrows are drawn in BMW's style.

## 0.11.0

CarPlay's cluster map patch is applied in CarPlay's memory each time it
starts, and `/usr/bin/carplay` stays as it ships: no write of the system
partition to patch, remove or recover it. Updating from an earlier version
puts the original file back and keeps the map, with at most one head-unit
restart; where CarPlay already runs the earlier patch, none.

## 0.10.13

A turn card can show the next manoeuvre over the cluster map, below the
position arrow or at the top; it is off unless turned on in the app.

## 0.10.12

The diagnostic journal is kept in memory and written to storage only around
failures and at shutdown, which greatly reduces writes to the head unit's
storage.

