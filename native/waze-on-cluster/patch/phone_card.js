// SPDX-License-Identifier: GPL-3.0-or-later
/* This fork's phone turn card (PATCH.md "The phone's turn card"): while
 * someone asks for it, the phone draws its own turn card at the top of the
 * cluster map, for any navigation app: the full card, with the arrival time
 * at the foot of the map ("phone"), or a one-line card without it
 * ("compact"). The plan is not touched and carplay is not restarted:
 * libwocpatch.so reads FILE as each phone session starts, which then starts
 * with the card asked for, and while a session runs it switches to the
 * card FILE asks for (preload/wocpatch.c "The phone's own turn card").
 *
 *   FILE  carplay.phonecard:
 *         `phonecard <UUID> <off|phone|compact> <the full card's safe area> <the compact one's>`
 *
 * A request belongs to the patch.sock connection that made it
 * ({"cmd":"phone-card","value":"phone"|"compact"}) and goes when that
 * connection asks "off" or closes; the newest request standing is the one
 * written, "off" with none. FILE is there while this boot armed carplay (its
 * folder is there), a request standing or not, so that each session has the
 * cards to switch between. Nothing is kept across restarts: FILE is in /run,
 * which every head-unit start empties, and an asker asks again when it
 * connects.
 *
 * Armed means carplay.env is there (inmem.js writes it as the boot step
 * arms carplay, and removes it with the patch): without it FILE goes too.
 */
'use strict';

var fs = require('fs');
var path = require('path');
var inmem = require('./inmem.js');

/* The cluster's display in CarPlay 22.28.3's info. */
var UUID = 'dd44b566-fa53-4893-b573-b6344b262958';
var FILE = path.join(inmem.RUN_DIR, 'carplay.phonecard');
/* The phone's card: the full one at the top of the map, with the arrival
 * time at the foot of the area; the compact one, one line high, with the
 * arrival time under the car's arrow. */
var SAFES = { phone: '504x440+286+0', compact: '400x328+338+0' };
var VALUES = Object.keys(SAFES).concat(['off']);

function line(value) { return 'phonecard ' + UUID + ' ' + (value || 'off') + ' ' + SAFES.phone + ' ' + SAFES.compact + '\n'; }

function readOr(f) { try { return fs.readFileSync(f, 'utf8'); } catch (e) { return null; } }

function Requests(file) {
    this.file = file || FILE;
    this.armed = path.join(path.dirname(this.file), 'carplay.env');
    this.list = [];
}

/* owner asks for value: { ok: true, current } or { ok: false, reason }. */
Requests.prototype.ask = function (owner, value) {
    if (VALUES.indexOf(value) < 0) return { ok: false, reason: 'value must be ' + VALUES.join(', ') };
    this.list = this.list.filter(function (r) { return r.owner !== owner; });
    if (value !== 'off') this.list.push({ owner: owner, value: value });
    return { ok: true, current: this.current() };
};

/* owner's request gone (its connection closed): whether it had one. */
Requests.prototype.release = function (owner) {
    var n = this.list.length;
    this.list = this.list.filter(function (r) { return r.owner !== owner; });
    return this.list.length !== n;
};

/* The value written for the next session: the newest request's, or null. */
Requests.prototype.current = function () { return this.list.length ? this.list[this.list.length - 1].value : null; };

/* FILE made to say the current request, "off" with none: written by
 * rename, readable by carplay's user, only while this boot armed carplay;
 * otherwise removed, and the request waits for the next sync.
 * { written: true } or { written: false, reason }. Never throws. */
Requests.prototype.sync = function () {
    var text = line(this.current());
    try {
        if (!fs.existsSync(this.armed)) {
            if (readOr(this.file) !== null) fs.unlinkSync(this.file);
            return { written: false, reason: 'carplay is not armed this boot' };
        }
        if (readOr(this.file) === text) return { written: true };
        var tmp = this.file + '.tmp';
        fs.writeFileSync(tmp, text, { mode: 0o644 });
        fs.chmodSync(tmp, 0o644);
        fs.renameSync(tmp, this.file);
        return { written: true };
    } catch (e) {
        return { written: false, reason: e.message };
    }
};

module.exports = { UUID: UUID, FILE: FILE, SAFES: SAFES, VALUES: VALUES, line: line, Requests: Requests };
