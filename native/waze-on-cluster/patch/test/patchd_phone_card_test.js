#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
/* patchd's {"cmd":"phone-card"} (this fork's phone turn card,
 * phone_card.js): a request is its connection's. Where carplay is not armed
 * this boot (no carplay.env in the preload folder) it is kept and not
 * written; once carplay is armed, patchd writes it within WOC_PHONE_CARD_MS,
 * without a status, and once it is not, removes it. The
 * file names the cluster, the card asked for and the safe areas of both of
 * the phone's cards, readable by carplay's user; the newest request standing
 * is the one written; "off" or the asker's close withdraws its own, the one
 * under it written again, and with none the file says off. A value it does
 * not know is refused and nothing changes. Every status carries phone_card.
 * carplay is never started, stopped or killed for it.
 *
 *   node patchd_phone_card_test.js
 */
'use strict';
var cp = require('child_process');
var fs = require('fs');
var net = require('net');
var path = require('path');
var tmp = require('./tmp.js');

var PATCHD = path.join(__dirname, '..', 'patchd.js');
var dir = tmp.dir();
var SOCK = path.join(dir, 'sock', 'patch.sock');
var RUN = path.join(dir, 'run');
var FILE = path.join(RUN, 'carplay.phonecard');
var BIN = path.join(dir, 'bin');
var CALLS = path.join(dir, 'systemctl.calls');
fs.mkdirSync(BIN);
fs.writeFileSync(CALLS, '');
fs.writeFileSync(path.join(BIN, 'systemctl'), '#!/bin/sh\necho "$*" >> "' + CALLS + '"\n');
fs.chmodSync(path.join(BIN, 'systemctl'), 0o755);

var ENV = Object.assign({}, process.env, {
    PATH: BIN + path.delimiter + process.env.PATH,
    WOC_PATCH_SOCK: SOCK,
    WOC_PATCH_GROUP: '',
    WOC_LOCAL_CONF: path.join(dir, 'local.conf'),
    WOC_STATE_DIR: dir,
    WOC_PRELOAD_DIR: RUN,
    WOC_CARPLAY: path.join(dir, 'no-carplay'),
    WOC_AAPD: path.join(dir, 'no-aapd'),
    WOC_AAPD_CONF: path.join(dir, 'no-aapd.conf'),
    WOC_STREAM_STATE: path.join(dir, 'no-stream.json'),
    WOC_RESYNC_FILE: path.join(dir, 'resync.json'),
    WOC_RECMGR_CONF: path.join(dir, 'no-recmgr'),
    WOC_RECMGR_AT_BOOT: path.join(dir, 'no-recmgr-at-boot.json'),
    WOC_PROC_STAT: path.join(dir, 'no-stat'),
    WOC_BOOT_ID: path.join(dir, 'no-boot-id'),
    WOC_MOUNT: path.join(dir, 'no-mount'),
    WOC_PROC_MOUNTS: path.join(dir, 'no-mounts'),
    WOC_CAPTURE_SOCK: path.join(dir, 'no-capture.sock'),
    WOC_DLT_RECEIVE: path.join(dir, 'no-dlt-receive'),
    WOC_DLT_RETRY_MS: '600000',
    WOC_REMOUNT_LOCK: path.join(dir, 'remount.lock'),
    WOC_REBOOT_CMD: path.join(dir, 'no-reboot'),
    WOC_PHONE_CARD_MS: '300',
});
var out = '';
var patchd = cp.spawn(process.execPath, [PATCHD], { env: ENV, stdio: ['ignore', 'pipe', 'pipe'] });
patchd.stdout.on('data', function (d) { out += d; });
patchd.stderr.on('data', function (d) { out += d; });

function sleep(ms) { return new Promise(function (r) { setTimeout(r, ms); }); }
function text(f) { try { return fs.readFileSync(f, 'utf8'); } catch (e) { return null; } }
function mode(f) { try { return (fs.statSync(f).mode & 0o777).toString(8); } catch (e) { return null; } }

/* A connection that stays: ask(cmd) resolves to its next phone-card reply
 * or refusal, status() to the next status it gets after being called. */
function client() {
    return new Promise(function (resolve, reject) {
        var s = net.connect(SOCK), buf = '', waiting = [];
        s.setEncoding('utf8');
        s.on('error', reject);
        s.on('data', function (d) {
            buf += d;
            var i;
            while ((i = buf.indexOf('\n')) >= 0) {
                var m = null;
                try { m = JSON.parse(buf.slice(0, i)); } catch (e) {}
                buf = buf.slice(i + 1);
                if (!m) continue;
                waiting = waiting.filter(function (w) { if (w.want(m)) { w.resolve(m); return false; } return true; });
            }
        });
        function wait(want) {
            return new Promise(function (res, rej) {
                var w = { want: want, resolve: res };
                waiting.push(w);
                setTimeout(function () { rej(new Error('nothing came')); }, 5000);
            });
        }
        s.on('connect', function () {
            resolve({
                ask: function (cmd) {
                    var p = wait(function (m) { return m.ev === 'phone-card-reply' || (m.ev === 'refused' && m.cmd === 'phone-card'); });
                    s.write(JSON.stringify(cmd) + '\n');
                    return p;
                },
                status: function () {
                    var p = wait(function (m) { return m.ev === 'status'; });
                    s.write('{"cmd":"status"}\n');
                    return p;
                },
                close: function () { s.end(); return sleep(200); },
            });
        });
    });
}

var fails = 0;
function ok(name, cond, detail) {
    process.stdout.write((cond ? 'ok   ' : 'FAIL ') + name + (detail !== undefined && !cond ? '  — ' + detail : '') + '\n');
    if (!cond) fails++;
}

var UUID = 'dd44b566-fa53-4893-b573-b6344b262958';
function req(card) { return 'phonecard ' + UUID + ' ' + card + ' 504x440+286+0 400x328+338+0\n'; }
var PHONE = req('phone'), COMPACT = req('compact'), OFF = req('off');

(async function () {
    for (var t = 0; t < 5000 && out.split('patchd listening').length < 2; t += 50) await sleep(50);
    var a = await client(), b = await client(), r, s;

    r = await a.ask({ cmd: 'phone-card', value: 'phone' });
    ok('not armed this boot: phone kept, not written, said so', r.ok === true && r.phone_card === 'phone' && r.written === false &&
        /not armed/.test(r.reason) && text(FILE) === null, JSON.stringify(r));
    fs.mkdirSync(RUN);
    await sleep(700);
    ok('the folder alone is not armed: not written', text(FILE) === null, text(FILE));
    fs.writeFileSync(path.join(RUN, 'carplay.env'), 'LD_PRELOAD=x\n');
    for (var u = 0; u < 2000 && text(FILE) === null; u += 50) await sleep(50);
    ok('armed: written without a status, readable by carplay\'s user', text(FILE) === PHONE && mode(FILE) === '644',
        JSON.stringify([text(FILE), mode(FILE)]));
    s = await a.status();
    ok('every status carries phone', s.phone_card === 'phone', JSON.stringify(s.phone_card));

    r = await b.ask({ cmd: 'phone-card', value: 'compact' });
    ok('a second asker: its compact, the newest, written', r.ok === true && r.phone_card === 'compact' && r.written === true &&
        text(FILE) === COMPACT, JSON.stringify([r, text(FILE)]));
    s = await a.status();
    ok('every status carries the one written', s.phone_card === 'compact', JSON.stringify(s.phone_card));

    await b.close();
    ok('the second asker gone: the first one\'s phone written again', text(FILE) === PHONE, text(FILE));

    r = await a.ask({ cmd: 'phone-card', value: 'top' });
    ok('a value it does not know: refused, the file as it was', r.ev === 'refused' && /phone, compact, off/.test(r.reason) &&
        text(FILE) === PHONE, JSON.stringify([r, text(FILE)]));

    r = await a.ask({ cmd: 'phone-card', value: 'off' });
    s = await a.status();
    ok('off: none standing, the file says off, the status says null', r.ok === true && r.phone_card === null && text(FILE) === OFF &&
        s.phone_card === null, JSON.stringify([r, s.phone_card, text(FILE)]));

    r = await a.ask({ cmd: 'phone-card', value: 'compact' });
    ok('asked again: written', r.ok === true && text(FILE) === COMPACT, text(FILE));
    await a.close();
    ok('the asker gone: the file says off', text(FILE) === OFF, text(FILE));
    fs.writeFileSync(FILE, 'garbage\n');
    for (var g = 0; g < 2000 && text(FILE) !== OFF; g += 50) await sleep(50);
    ok('a file someone else wrote: made to say the request again', text(FILE) === OFF, text(FILE));

    var c = await client();
    s = await c.status();
    ok('a new connection: none standing', s.phone_card === null, JSON.stringify(s.phone_card));
    fs.unlinkSync(path.join(RUN, 'carplay.env'));
    for (var v = 0; v < 2000 && text(FILE) !== null; v += 50) await sleep(50);
    ok('carplay no longer armed: the file gone', text(FILE) === null, text(FILE));
    await c.close();

    var calls = fs.readFileSync(CALLS, 'utf8');
    ok('carplay never started, stopped, restarted or killed for it', !/^(start|stop|restart|try-restart|kill|reload-or-restart)\b/m.test(calls), calls);
    ok('patchd logged each change', /phone card: phone asked for/.test(out) && /phone card: its asker gone/.test(out), out.slice(-2000));
})().catch(function (e) { ok('no exception', false, e.stack); }).then(function () {
    patchd.kill();
    process.stdout.write(fails ? fails + ' FAILED\n' : 'all passed\n');
    process.exit(fails ? 1 : 0);
});
