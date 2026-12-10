#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
/* Proves patchd's view areas test (view_areas.js, a test of this fork's) on
 * a synthetic carplay (synthetic_carplay.js): {"cmd":"phone-card",
 * "value":"areas"} is refused, nothing written, while carplay runs no patch
 * or patchd may not restart it; where it may, the test's file is written
 * for carplay's next start, an area asked for earlier goes, carplay is
 * restarted (SIGKILL, start) and runs the plan as before, which stays
 * untouched, and the status says areas. {"cmd":"view-area"} writes the area
 * and the ShowUI URL of the name given for carplay's thread, readable by
 * its user, and refuses a bad value or name, or a test that is off, the
 * file as it was. "off" removes both files and restarts carplay; off again
 * restarts nothing; another value, or a safe area, is refused. Runs the
 * real patchd.js and carplay_patch.js with the fakes patchd_patch_test.js
 * uses (systemctl, mount, recmgr list and /proc: carplay_proc.js).
 *
 *   node patchd_view_areas_test.js
 */
'use strict';

var car = require('./head_unit_env.js');   /* a HIGH head unit, coded KI_KOMBI_VARIANT 7 */
var carplayProc = require('./carplay_proc.js');
var synthetic = require('./synthetic_carplay.js');

var fs = require('fs');
var net = require('net');
var path = require('path');
var tmp = require('./tmp.js');
var cp = require('child_process');

var PATCHD = path.join(__dirname, '..', 'patchd.js');

var fails = 0;
function ok(name, cond, detail) {
    process.stdout.write((cond ? 'ok   ' : 'FAIL ') + name + (detail !== undefined && !cond ? '  — ' + detail : '') + '\n');
    if (!cond) fails++;
}

var dir = tmp.dir();
var TGT = path.join(dir, 'carplay');
var DROPIN = path.join(dir, 'carplay.service.d', '50-waze-on-cluster.conf');
var SYSTEMD = path.join(dir, 'systemd.json');
var CALLS = path.join(dir, 'systemctl.calls');
var MOUNTS = path.join(dir, 'mounts');
var MOUNT_CALLS = path.join(dir, 'mount.calls');
var RECMGR = path.join(dir, 'recmgr-restartlist.conf');
var PROC_STAT = path.join(dir, 'stat');
var STATE = path.join(dir, 'var');
var RUN = path.join(dir, 'run');
var LIB = path.join(dir, 'libwocpatch.so');
var PASSWD = path.join(dir, 'passwd');
var PROC = path.join(dir, 'proc');
var BIN = path.join(dir, 'bin');
var CONF = path.join(RUN, 'carplay.viewareas');
var CTL = path.join(RUN, 'carplay.viewarea');
var BOOT_S = Math.floor(Date.now() / 1000) - 60;
fs.writeFileSync(TGT, synthetic.build({}).buf, { mode: 0o755 });
fs.writeFileSync(PROC_STAT, 'cpu  1 2 3\nbtime ' + BOOT_S + '\n');
fs.writeFileSync(LIB, 'a stand-in for libwocpatch.so\n');
fs.writeFileSync(PASSWD, 'root:x:0:0::/:/bin/sh\ncia_13002:x:13002:13002::/:/bin/false\n');
fs.writeFileSync(CALLS, '');
fs.writeFileSync(MOUNT_CALLS, '');
fs.writeFileSync(MOUNTS, '/dev/root / ext4 ro 0 0\n');
fs.mkdirSync(BIN);
fs.mkdirSync(PROC);
/* carplay in recmgr's restart lists as loaded at this boot, or not. */
function setRecmgr(names) {
    fs.writeFileSync(RECMGR, '[Whitelist]\n' + names.join('\n') + '\n[WhitelistExitSuccess]\n' + names.join('\n') + '\n');
    fs.utimesSync(RECMGR, BOOT_S - 3600, BOOT_S - 3600);
}

/* systemctl as patchd_patch_test.js fakes it: each call recorded, a start
 * runs carplay from the file on disk, armed when this boot's env file is
 * there, and the drop-in loaded; restart and stop do nothing (and must
 * never come). */
fs.writeFileSync(path.join(BIN, 'systemctl'), '#!' + process.execPath + '\n' + [
    "var fs = require('fs'), proc = require(" + JSON.stringify(path.join(__dirname, 'carplay_proc.js')) + ");",
    "var P = " + JSON.stringify(PROC) + ", T = " + JSON.stringify(TGT) + ", RUN = " + JSON.stringify(RUN) + ", ST = " + JSON.stringify(SYSTEMD) + ";",
    "var st = JSON.parse(fs.readFileSync(ST, 'utf8')), a = process.argv.slice(2);",
    "fs.appendFileSync(" + JSON.stringify(CALLS) + ", a.join(' ') + '\\n');",
    "if (a[0] === 'show' && a.indexOf('DropInPaths') >= 0) process.stdout.write('DropInPaths=' + " + JSON.stringify(DROPIN) + " + '\\n');",
    "else if (a[0] === 'show' && (a.indexOf('Environment') >= 0 || a.indexOf('User') >= 0)) {",
    "    if (a.indexOf('Environment') >= 0) process.stdout.write('Environment=LD_PRELOAD=/usr/lib/libschedconfig.so.1\\n');",
    "    if (a.indexOf('User') >= 0) process.stdout.write('User=cia_13002\\n');",
    "}",
    "else if (a[0] === 'show') process.stdout.write('MainPID=' + st.pid + '\\nInvocationID=inv-' + st.pid + '\\nExecMainStartTimestampMonotonic=5\\n');",
    "else if (a[0] === 'start') proc.start(P, st.pid, T, RUN);",
    "else if (a[0] === 'is-active') process.stdout.write('active\\n');",
].join('\n') + '\n');
fs.chmodSync(path.join(BIN, 'systemctl'), 0o755);
fs.writeFileSync(path.join(BIN, 'journalctl'), '#!/bin/sh\nexit 0\n');
fs.chmodSync(path.join(BIN, 'journalctl'), 0o755);
var MOUNT = path.join(dir, 'mount');
fs.writeFileSync(MOUNT, '#!/bin/sh\necho "$*" >> "' + MOUNT_CALLS + '"\n');
fs.chmodSync(MOUNT, 0o755);

function sleep(ms) { return new Promise(function (r) { setTimeout(r, ms); }); }
/* A dummy carplay main process; .died resolves to the signal that ended it. */
function dummyCarplay() {
    var c = cp.spawn(process.execPath, ['-e', 'setInterval(function () {}, 1e6)'], { stdio: 'ignore' });
    c.died = new Promise(function (r) { c.on('exit', function (code, signal) { r(signal || code); }); });
    return c;
}
function setUnit(pid) { fs.writeFileSync(SYSTEMD, JSON.stringify({ pid: pid })); }
/* carplay (re)started as the boot step leaves it: armed when it is. */
function nextStart() { return carplayProc.start(PROC, JSON.parse(fs.readFileSync(SYSTEMD, 'utf8')).pid, TGT, RUN); }
function diedWithin(c) { return Promise.race([c.died, sleep(5000).then(function () { return 'still running'; })]); }
var callsSeen = 0;
/* systemctl's calls since the last look that would start, stop or kill
 * carplay: every call but the reads (show, and boot recovery's
 * is-system-running). */
function changes() {
    var all = fs.readFileSync(CALLS, 'utf8').split('\n').filter(Boolean), fresh = all.slice(callsSeen);
    callsSeen = all.length;
    return fresh.filter(function (l) { return !/^(show |is-system-running$)/.test(l); });
}
function planText() { try { return fs.readFileSync(path.join(STATE, 'inmem-carplay.plan'), 'utf8'); } catch (e) { return null; } }
function text(f) { try { return fs.readFileSync(f, 'utf8'); } catch (e) { return null; } }
function mode(f) { try { return (fs.statSync(f).mode & 0o777).toString(8); } catch (e) { return null; } }

var SOCK = path.join(dir, 'sock', 'patch.sock');
var ENV = {
    PATH: BIN + path.delimiter + process.env.PATH,
    WOC_PATCH_SOCK: SOCK, WOC_CARPLAY: TGT, WOC_MOUNT: MOUNT, WOC_PROC_MOUNTS: MOUNTS, WOC_RESTART_POLL_MS: '20',
    WOC_RECMGR_CONF: RECMGR, WOC_CARPLAY_DROPIN: DROPIN, WOC_RECMGR_AT_BOOT: path.join(dir, 'no-recmgr-at-boot.json'),
    WOC_PROC_STAT: PROC_STAT, WOC_BOOT_ID: path.join(dir, 'no-boot-id'), WOC_CAPTURE_SOCK: path.join(dir, 'no-capture.sock'),
    WOC_DLT_RECEIVE: path.join(dir, 'no-dlt-receive'), WOC_DLT_RETRY_MS: '600000', WOC_REBOOT_CMD: path.join(dir, 'no-reboot'),
    WOC_STATE_DIR: STATE, WOC_PRELOAD_DIR: RUN, WOC_PRELOAD_LIB: LIB, WOC_PASSWD: PASSWD,
    WOC_REMOUNT_LOCK: path.join(dir, 'sock', 'remount.lock'), WOC_PROC: PROC,
    WOC_AAPD: path.join(dir, 'no-aapd'), WOC_AAPD_CONF: path.join(dir, 'no-aapd.conf'), WOC_LOCAL_CONF: path.join(dir, 'local.conf'),
    WOC_CAPTURE_UNIT: path.join(dir, 'no-capture.service'), WOC_STREAM_STATE: path.join(dir, 'no-stream.json'),
    WOC_RESYNC_FILE: path.join(dir, 'resync.json'),
};
/* view_areas.js in this process names the files patchd writes. */
process.env.WOC_PRELOAD_DIR = RUN;
var va = require('../view_areas.js');
setUnit(0);
setRecmgr(['HBAdasMgu']);
var patchd = cp.spawn(process.execPath, [PATCHD], { env: Object.assign({}, process.env, ENV), stdio: ['ignore', 'ignore', 'inherit'] });

/* Connect, wait for the status patchd sends on connect, optionally send
 * cmd, and resolve to the first status done(msg) accepts. */
function session(cmd, done) {
    return new Promise(function (resolve, reject) {
        var c = net.connect(SOCK), buf = '', sent = !cmd;
        var timer = setTimeout(function () { c.destroy(); reject(new Error('timed out waiting on ' + JSON.stringify(cmd))); }, 30000);
        c.setEncoding('utf8');
        c.on('error', reject);
        c.on('data', function (d) {
            buf += d;
            var i;
            while ((i = buf.indexOf('\n')) >= 0) {
                var m = JSON.parse(buf.slice(0, i));
                buf = buf.slice(i + 1);
                if (m.ev !== 'status' && m.ev !== 'refused') continue;
                if (!sent) { sent = true; c.write(JSON.stringify(cmd) + '\n'); continue; }
                if (done(m)) { clearTimeout(timer); c.destroy(); resolve(m); return; }
            }
        });
    });
}
function status() { return session(null, function (m) { return m.state !== 'busy' && m.busy !== 'carplay'; }); }
function op(cmd) { return session(cmd, function (m) { return m.state === 'error' || m.carplay === 'restarted' || m.carplay === 'deferred'; }); }

/* One command on its own connection: the first reply named ev (or a
 * refusal of the command). */
function ask(cmd, ev) {
    return new Promise(function (resolve, reject) {
        var c = net.connect(SOCK), buf = '';
        var timer = setTimeout(function () { c.destroy(); reject(new Error('no ' + ev)); }, 30000);
        c.setEncoding('utf8');
        c.on('error', reject);
        c.on('connect', function () { c.write(JSON.stringify(cmd) + '\n'); });
        c.on('data', function (d) {
            buf += d;
            var i;
            while ((i = buf.indexOf('\n')) >= 0) {
                var m = JSON.parse(buf.slice(0, i));
                buf = buf.slice(i + 1);
                if (m.ev === ev || (m.ev === 'refused' && m.cmd === cmd.cmd)) { clearTimeout(timer); c.destroy(); resolve(m); return; }
            }
        });
    });
}
/* The status once patchd has settled what a change started: patched with
 * nothing busy, for up to 5 s. */
async function settled() {
    var r = await status();
    for (var i = 0; i < 50 && !(r.state === 'patched' && !r.busy); i++) {
        await sleep(100);
        r = await status();
    }
    return r;
}
function phoneCard(value, safe) { return ask(safe === undefined ? { cmd: 'phone-card', value: value } : { cmd: 'phone-card', value: value, safe: safe }, 'phone-card-reply'); }
function viewArea(value, url) { return ask(url === undefined ? { cmd: 'view-area', value: value } : { cmd: 'view-area', value: value, url: url }, 'view-area-reply'); }

async function main() {
    for (var i = 0; i < 200 && !fs.existsSync(SOCK); i++) await sleep(25);
    var r, pc, dummy, started;

    /* CarPlay's patch, planned while patchd may not restart carplay: it
     * waits for carplay's next start, which then runs the plan. */
    dummy = dummyCarplay();
    setUnit(dummy.pid);
    nextStart();
    r = await op({ cmd: 'apply', panel: 'high', mode: 'avb' });
    ok('the Patch button plans the patch, for carplay\'s next start', r.carplay === 'deferred' && !!planText(), JSON.stringify(r));
    nextStart();
    r = await status();
    ok('carplay runs the plan; the test is off', r.state === 'patched' && r.phoneCard === 'off' && !fs.existsSync(CONF), JSON.stringify(r));
    var plan = planText();

    /* Not while patchd may not restart carplay: nothing written. */
    changes();
    pc = await phoneCard('areas');
    ok('areas where carplay may not be restarted: refused, nothing written, carplay untouched', pc.ok === false && /may not be restarted/.test(pc.reason) &&
        !fs.existsSync(CONF) && changes().length === 0, JSON.stringify(pc));

    /* Where it may: the file for carplay's next start, carplay restarted
     * and running the plan as before, untouched. */
    setRecmgr(['HBAdasMgu', 'carplay']);
    fs.writeFileSync(CTL, '2\n');
    dummy = dummyCarplay();
    setUnit(dummy.pid);
    nextStart();
    changes();
    pc = await phoneCard('areas');
    var died = await diedWithin(dummy);
    r = await settled();
    started = changes();
    ok('areas: on, then carplay killed and started', pc.ok === true && pc.value === 'areas' && died === 'SIGKILL' &&
        started.some(function (l) { return /^start carplay\.service/.test(l); }), JSON.stringify([pc, died, started]));
    ok('areas: the file names the cluster, the area file and the two areas, readable by carplay\'s user; the earlier area gone',
        text(CONF) === 'viewareas dd44b566-fa53-4893-b573-b6344b262958 ' + CTL + ' 504x440+286+0 400x328+338+0\n' && mode(CONF) === '644' &&
        !fs.existsSync(CTL), JSON.stringify([text(CONF), mode(CONF)]));
    ok('areas: carplay runs the plan as before, which is untouched; the status says areas', r.state === 'patched' && r.phoneCard === 'areas' &&
        !r.pending && planText() === plan, JSON.stringify(r));

    /* The areas and the URLs, for carplay's thread. */
    var v = await viewArea(2);
    ok('view-area 2: written for carplay, readable by its user', v.ok === true && v.value === 2 && v.url === null && text(CTL) === '2\n' && mode(CTL) === '644',
        JSON.stringify(v));
    var bad = [await viewArea(3), await viewArea('1'), await viewArea(0.5), await viewArea(-1)];
    ok('view-area 3, "1", 0.5 or -1: refused, the file as it was', bad.every(function (b) { return b.ok === false && /0 to 2/.test(b.reason); }) &&
        text(CTL) === '2\n', JSON.stringify(bad));
    v = await viewArea(1, 'map');
    ok('view-area 1 with url map: the area and the map-only ShowUI URL', v.ok === true && v.url === 'map' &&
        text(CTL) === '1 maps:/car/instrumentcluster/map\n', JSON.stringify(v));
    var vb = await viewArea(1, 'x');
    ok('view-area with an unknown url: refused, the file as it was', vb.ok === false && /eta, map, phone/.test(vb.reason) &&
        text(CTL) === '1 maps:/car/instrumentcluster/map\n', JSON.stringify(vb));
    v = await viewArea(0, 'phone');
    var ve = await viewArea(2, 'eta');
    ok('view-area 0 with phone, 2 with eta: the phone\'s card URL, then the arrival-time card\'s', v.ok === true && ve.ok === true &&
        text(CTL) === '2 maps:/car/instrumentcluster?showETA=yes\n' && va.URLS.phone === 'maps:/car/instrumentcluster?showETA=yes&maneuverLayout=topaligned',
        JSON.stringify([v, ve]));

    /* Values the test does not take. */
    var pt = await phoneCard('top'), ps = await phoneCard('areas', '504x376+286+0');
    ok('phone card top, or areas with a safe area: refused, the test as it was', pt.ok === false && /areas or off/.test(pt.reason) &&
        ps.ok === false && /no safe area/.test(ps.reason) && fs.existsSync(CONF), JSON.stringify([pt, ps]));

    /* Off: both files gone, carplay restarted. */
    dummy = dummyCarplay();
    setUnit(dummy.pid);
    nextStart();
    changes();
    pc = await phoneCard('off');
    died = await diedWithin(dummy);
    r = await settled();
    started = changes();
    ok('off: both files gone, then carplay killed and started', pc.ok === true && !fs.existsSync(CONF) && !fs.existsSync(CTL) &&
        died === 'SIGKILL' && started.some(function (l) { return /^start carplay\.service/.test(l); }), JSON.stringify([pc, died, started]));
    ok('off: carplay runs the plan, the status says off', r.state === 'patched' && r.phoneCard === 'off' && planText() === plan, JSON.stringify(r));
    v = await viewArea(1);
    ok('view-area while the test is off: refused, nothing written', v.ok === false && /is off/.test(v.reason) && !fs.existsSync(CTL), JSON.stringify(v));
    changes();
    pc = await phoneCard('off');
    await sleep(300);
    ok('off again: nothing to do, carplay untouched', pc.ok === true && changes().length === 0, JSON.stringify(pc));

    /* Not while carplay runs stock. */
    r = await op({ cmd: 'revert' });
    nextStart();
    r = await status();
    pc = await phoneCard('areas');
    ok('areas while carplay runs no patch: refused, nothing written', r.state !== 'patched' && pc.ok === false && /does not run/.test(pc.reason) &&
        !fs.existsSync(CONF), JSON.stringify([r.state, pc]));

    var all = fs.readFileSync(CALLS, 'utf8');
    ok('never systemctl restart or stop', !/^(restart|stop|try-restart|reload-or-restart)\b/m.test(all), all);
    dummy.kill();
}

main().catch(function (e) { ok('no exception', false, e.stack); }).then(function () {
    patchd.kill();
    void car;
    process.stdout.write(fails ? fails + ' FAILED\n' : 'all passed\n');
    process.exit(fails ? 1 : 0);
});
