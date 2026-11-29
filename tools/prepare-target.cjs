'use strict';

const fs = require('node:fs');
const path = require('node:path');
const targets = new Map([['2.2091','6.1.0'], ['2.2081','5.0.0']]);
const game = process.argv[2];
const geode = targets.get(game);
if (!geode) throw new RangeError(`Unsupported Geometry Dash version: ${game}`);
const file = path.join(__dirname,'..','mod.json');
const manifest = JSON.parse(fs.readFileSync(file,'utf8'));
fs.writeFileSync(file,JSON.stringify({ ...manifest, geode, gd:{win:game} },null,2)+'\n');
