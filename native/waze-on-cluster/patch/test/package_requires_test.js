#!/usr/bin/env node
// SPDX-License-Identifier: GPL-3.0-or-later
/* Every script the package ships (component.json's files) finds, in the
 * package, each local module it requires: a require('./x.js') of a file the
 * package lacks stops that script on the head unit ("Cannot find module"),
 * as patchd did in this fork's 0.16.8 without phone_card.js.
 *
 *   node package_requires_test.js
 */
'use strict';
var fs = require('fs');
var path = require('path');

var ROOT = path.join(__dirname, '..', '..');
var files = JSON.parse(fs.readFileSync(path.join(ROOT, 'component.json'), 'utf8')).files;
var shipped = {};
files.forEach(function (f) { shipped[f.path] = f.from; });

var fails = 0, checked = 0;
Object.keys(shipped).forEach(function (p) {
    var from = shipped[p];
    if (!/\.js$/.test(from)) return;
    var text = fs.readFileSync(path.join(ROOT, from), 'utf8'), re = /require\('\.\/([^']+)'\)/g, m;
    while ((m = re.exec(text))) {
        checked++;
        var dep = path.posix.normalize(path.posix.join(path.posix.dirname(p), m[1]));
        if (!Object.prototype.hasOwnProperty.call(shipped, dep)) {
            process.stdout.write('FAIL ' + p + ' requires ./' + m[1] + ', which the package does not ship\n');
            fails++;
        }
    }
});
process.stdout.write((fails ? 'FAIL ' : 'ok   ') + 'every shipped script\'s ' + checked + ' local requires are in the package\n');
process.stdout.write(fails ? fails + ' FAILED\n' : 'all passed\n');
process.exit(fails ? 1 : 0);
