// SPDX-License-Identifier: GPL-3.0-or-later
/* The view areas test, a test of this fork's (PATCH.md "The view areas
 * test"): with CarPlay's patch running, carplay's next start advertises
 * more than one view area on the cluster, each with its own safe area, and
 * the phone is asked for one of them, and for a ShowUI URL, while carplay
 * runs, with no new session. The plan is not touched. Off unless turned on
 * this boot: its files are in the preload's folder in /run, which every
 * head-unit start empties.
 *
 *   CONF  carplay.viewareas: `viewareas <UUID> <CTL> <safe area> ...`, read
 *         by libwocpatch.so when carplay starts (preload/wocpatch.c)
 *   CTL   carplay.viewarea: `<index>[ <URL>]`, read by the library's thread
 *         each time it is written after that start
 *
 * patchd's {"cmd":"phone-card"} turns it on and off, and its
 * {"cmd":"view-area"} asks for an area (patchd.js).
 */
'use strict';

var fs = require('fs');
var path = require('path');
var inmem = require('./inmem.js');
var locator = require('./carplay_locate.js');

/* The cluster's display in CarPlay 22.28.3's info. */
var UUID = 'dd44b566-fa53-4893-b573-b6344b262958';
var CONF = path.join(inmem.RUN_DIR, 'carplay.viewareas');
var CTL = path.join(inmem.RUN_DIR, 'carplay.viewarea');
/* The areas after the plan's own (0): 1, the phone's own turn card at the
 * top of the map, with the arrival time where it is; 2, its compact one,
 * one line high. */
var SAFES = ['504x440+286+0', '400x328+338+0'];
/* The ShowUI URLs the address test sends: the arrival-time card's, the map
 * alone (the plan's), and the phone's own turn card at the top. */
var URLS = { eta: locator.SHOWUI_ETA_URL, map: locator.SHOWUI_URL, phone: locator.SHOWUI_ETA_URL + '&maneuverLayout=topaligned' };

function on() { return fs.existsSync(CONF); }

function line() { return ['viewareas', UUID, CTL].concat(SAFES).join(' ') + '\n'; }

/* Written by rename, readable by carplay's user. */
function put(f, text) {
    var tmp = f + '.tmp';
    try {
        fs.writeFileSync(tmp, text, { mode: 0o644 });
        fs.chmodSync(tmp, 0o644);
        fs.renameSync(tmp, f);
    } catch (e) {
        try { fs.unlinkSync(tmp); } catch (e2) {}
        throw e;
    }
}

function drop(f) { try { fs.unlinkSync(f); } catch (e) { if (e.code !== 'ENOENT') throw e; } }

/* On: the area an earlier start was asked for goes, and the file for
 * carplay's next start is written. Only where this boot armed carplay (the
 * folder is there). */
function turnOn() {
    if (!fs.existsSync(inmem.RUN_DIR)) throw new Error('no ' + inmem.RUN_DIR + ': carplay is not armed this boot');
    drop(CTL);
    put(CONF, line());
}

/* Off: both files go. Whether the test was on. */
function turnOff() {
    var was = on();
    drop(CONF);
    drop(CTL);
    return was;
}

/* The area value (0, the plan's own, to SAFES.length) and the ShowUI URL of
 * the name url (URLS), if any, written for carplay's thread while the test
 * is on: { ok: true, value, url } or { ok: false, reason }. */
function area(value, url) {
    if (typeof value !== 'number' || value !== Math.floor(value) || value < 0 || value > SAFES.length) {
        return { ok: false, reason: 'value must be 0 to ' + SAFES.length };
    }
    if (url === undefined) url = null;
    if (url !== null && !Object.prototype.hasOwnProperty.call(URLS, url)) return { ok: false, reason: 'url must be ' + Object.keys(URLS).join(', ') };
    if (!on()) return { ok: false, reason: 'the view areas test is off' };
    try { put(CTL, value + (url ? ' ' + URLS[url] : '') + '\n'); } catch (e) { return { ok: false, reason: 'not written: ' + e.message }; }
    return { ok: true, value: value, url: url };
}

module.exports = { UUID: UUID, CONF: CONF, CTL: CTL, SAFES: SAFES, URLS: URLS, on: on, line: line, turnOn: turnOn, turnOff: turnOff, area: area };
