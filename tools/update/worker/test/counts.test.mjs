// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { DatabaseSync } from 'node:sqlite';
import test from 'node:test';
import worker from '../src/index.mjs';

const KEY = 'owner-key-owner-key';
const EXE = 'Aestra-0.9.0-beta.2.2-windows-x64-setup.exe';
const HOST = 'https://update.aestra.studio';

/** D1 as the Worker uses it, on a real SQLite with the real table. */
function database() {
  const db = new DatabaseSync(':memory:');
  db.exec(readFileSync(new URL('../counts.sql', import.meta.url), 'utf8'));
  return {
    db,
    prepare: (sql) => ({
      bind: (...values) => ({
        run: async () => db.prepare(sql).run(...values),
        all: async () => ({ results: db.prepare(sql).all(...values).map((r) => ({ ...r })) }),
      }),
    }),
  };
}

function setup(counting = true) {
  const object = () => ({ size: 3, httpEtag: '"e"', body: new Response('abc').body });
  const env = { RELEASES: { get: async () => object(), head: async () => object() }, REPORTS_KEY: KEY };
  if (counting) env.COUNTS = database();
  const ask = async (path, headers = {}, method = 'GET') => {
    const waiting = [];
    const response = await worker.fetch(new Request(HOST + path, { method, headers }), env, { waitUntil: (p) => waiting.push(p) });
    await Promise.all(waiting);
    return response;
  };
  const rows = async () => (await (await ask('/counts?since=2026-01-01', { authorization: `Bearer ${KEY}` })).json()).counts;
  return { env, ask, rows };
}

test('downloads add up in one total per source', async () => {
  const { ask, rows } = setup();
  for (let i = 0; i < 3; i++) assert.equal((await ask(`/stable/windows-x64/${EXE}?from=youtube`)).status, 200);
  await ask(`/stable/windows-x64/${EXE}`);
  await ask(`/stable/windows-x64/${EXE}?from=someone@example.com`);
  const got = (await rows()).map(({ kind, version, source, n }) => [kind, version, source, n]);
  assert.deepEqual(got, [
    ['download', '0.9.0-beta.2.2', '', 1],
    ['download', '0.9.0-beta.2.2', 'other', 1],
    ['download', '0.9.0-beta.2.2', 'youtube', 3],
  ]);
});

test('a resumed piece, a look at the size, a robot and a prefetch are not downloads', async () => {
  const { ask, rows } = setup();
  const path = `/stable/windows-x64/${EXE}`;
  await ask(path, { range: 'bytes=500-' });
  await ask(path, {}, 'HEAD');
  await ask(path, { 'user-agent': 'Mozilla/5.0 (compatible; Discordbot/2.0)' });
  await ask(path, { 'sec-purpose': 'prefetch' });
  assert.deepEqual(await rows(), []);
});

test('update packages are counted apart from downloads', async () => {
  const { ask, rows } = setup();
  await ask('/stable/linux-x64/Aestra-0.9.0-linux-x64.tar.gz');
  assert.deepEqual((await rows()).map((r) => [r.kind, r.platform, r.version, r.n]), [['update', 'linux-x64', '0.9.0', 1]]);
});

test('a copy is counted only when it says it is the first time this week', async () => {
  const { ask, rows } = setup();
  await ask('/stable/linux-x64/latest.json'); // every Aestra before this, and every other day of the week
  await ask('/stable/linux-x64/latest.json', { 'x-aestra-version': '0.9.0' });
  assert.deepEqual(await rows(), []);
  await ask('/stable/linux-x64/latest.json', { 'x-aestra-week': 'first', 'x-aestra-version': '0.9.0' });
  await ask('/stable/linux-x64/latest.json', { 'x-aestra-week': 'first', 'x-aestra-version': 'my name' });
  assert.deepEqual((await rows()).map((r) => [r.kind, r.version, r.n]), [['week', '', 1], ['week', '0.9.0', 1]]);
});

test('nothing about the person reaches the database', async () => {
  const { env, ask } = setup();
  const headers = { 'cf-connecting-ip': '203.0.113.9', 'user-agent': 'Secret Browser', referer: 'https://a.example/me', 'cf-ipcountry': 'KE' };
  await ask(`/stable/windows-x64/${EXE}?from=discord`, headers);
  await ask('/stable/windows-x64/latest.json', { ...headers, 'x-aestra-week': 'first', 'x-aestra-version': '0.9.0' });
  assert.deepEqual(Object.keys({ ...env.COUNTS.db.prepare('SELECT * FROM counts').get() }), ['day', 'kind', 'platform', 'version', 'source', 'n']);
  const all = JSON.stringify(env.COUNTS.db.prepare('SELECT * FROM counts').all());
  for (const value of Object.values(headers)) assert.ok(!all.includes(value));
});

test('no database, or a broken one, never stops a download', async () => {
  const off = setup(false);
  assert.equal((await off.ask(`/stable/windows-x64/${EXE}`)).status, 200);
  assert.equal((await off.ask('/counts?since=2026-01-01', { authorization: `Bearer ${KEY}` })).status, 503);
  const broken = setup();
  broken.env.COUNTS = { prepare() { throw new Error('down'); } };
  assert.equal((await broken.ask(`/stable/windows-x64/${EXE}`)).status, 200);
});

test('only the owner reads the counts', async () => {
  const { ask } = setup();
  assert.equal((await ask('/counts?since=2026-01-01')).status, 401);
  assert.equal((await ask('/counts?since=2026-01-01', { authorization: 'Bearer wrong' })).status, 401);
  assert.equal((await ask('/counts?since=yesterday', { authorization: `Bearer ${KEY}` })).status, 400);
});
