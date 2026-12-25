import fs from 'node:fs';
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = dirname(fileURLToPath(import.meta.url));
const at = (...p) => join(root, ...p);
const step = process.argv[2];
const pre = process.argv.includes('--pre');
const given = process.argv.slice(3).filter(a => a !== '--pre');
const version = fs.readFileSync(at('version.txt'), 'utf8').trim();
const readJson = (p, d) => (fs.existsSync(p) ? JSON.parse(fs.readFileSync(p, 'utf8').replace(/^﻿/, '')) : d);
const repo = 'groun519/ebbmark';
const keyPath = at('secret', 'update.key.pem');
const historyPath = at('releases.json');
const out = at('dist', 'release');

function prepare() {
  if (!fs.existsSync(keyPath)) {
    const { privateKey } = crypto.generateKeyPairSync('ec', { namedCurve: 'prime256v1' });
    fs.writeFileSync(keyPath, privateKey.export({ type: 'pkcs8', format: 'pem' }), { flag: 'wx' });
  }
  const jwk = crypto.createPublicKey(fs.readFileSync(keyPath)).export({ format: 'jwk' });
  const xy = Buffer.concat([Buffer.from(jwk.x, 'base64url'), Buffer.from(jwk.y, 'base64url')]);
  fs.writeFileSync(at('src', 'update_key.h'), `#define UPDATE_PUBLIC_KEY {${[...xy].map(b => '0x' + b.toString(16).padStart(2, '0')).join(',')}}\n`);
}

function build() {
  prepare();
  console.log(execFileSync('powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', at('build.ps1')], { encoding: 'utf8' }).trim());
}

function pack(notes) {
  if (!notes.length) throw new Error('usage: node release.mjs pack "change 1" "change 2"');
  build();
  const text = notes.map(n => '· ' + n).join('\n');
  if (Buffer.byteLength(text) > 900) throw new Error('notes are too long for the app');
  const exe = fs.readFileSync(at('build', 'Ebbmark.exe'));
  const signed = Buffer.concat([Buffer.from(`Ebbmark-update\n${version}\n${text}\n`), exe]);
  const sig = crypto.sign('sha256', signed, { key: fs.readFileSync(keyPath), dsaEncoding: 'ieee-p1363' }).toString('hex');
  fs.rmSync(out, { recursive: true, force: true });
  fs.mkdirSync(out, { recursive: true });
  const older = readJson(historyPath, []).filter(r => r.version !== version);
  const log = [{ version, notes }, ...older].slice(0, 10).map(r => ({ ver: r.version, notes: r.notes.map(n => '· ' + n).join('\n') }));
  fs.writeFileSync(join(out, 'update.json'), JSON.stringify({ ver: version, notes: text, sig, log }));
  fs.writeFileSync(join(out, 'Ebbmark.exe'), exe);
  fs.writeFileSync(join(out, 'notes.md'), notes.map(n => '- ' + n).join('\n') + '\n');
  console.log(`packed v${version} in ${out}`);
}

function assertNoSecrets() {
  const values = readJson(at('secret', 'setup.values.json'), {});
  const secrets = Object.values(values).map(String).filter(v => v.length >= 8);
  const data = fs.readFileSync(join(out, 'Ebbmark.exe'));
  if (secrets.some(v => data.includes(v))) throw new Error('refusing to publish: Ebbmark.exe contains a private value');
}

function publish(notes) {
  pack(notes);
  assertNoSecrets();
  execFileSync('gh', ['release', 'create', `v${version}`, '--repo', repo, '--title', `Ebbmark v${version}`, ...(pre ? ['--prerelease'] : []), '--notes-file', join(out, 'notes.md'),
    join(out, 'Ebbmark.exe'), join(out, 'update.json')], { stdio: 'inherit' });
  const history = readJson(historyPath, []).filter(r => r.version !== version);
  history.unshift({ version, date: new Date().toLocaleDateString('sv-SE'), notes });
  fs.writeFileSync(historyPath, JSON.stringify(history, null, 2));
  console.log(`published v${version}`);
}

if (step === 'build') build();
else if (step === 'pack') pack(given);
else if (step === 'publish') publish(given);
else console.log('usage: node release.mjs build | pack "change 1" "change 2" | publish [--pre] "change 1" "change 2"');
