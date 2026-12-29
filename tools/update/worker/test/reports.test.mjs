// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
import assert from 'node:assert/strict';
import test from 'node:test';
import worker from '../src/index.mjs';
import { cleanReport, handleReports, lineFor } from '../src/reports.mjs';

class FakeBucket {
  constructor() { this.map = new Map(); }
  async put(key, body, opts) {
    if (opts?.onlyIf?.get?.('if-none-match') === '*' && this.map.has(key)) return null;
    this.map.set(key, body);
    return { key };
  }
  async get(key) { return this.map.has(key) ? { body: this.map.get(key) } : null; }
  async list({ prefix, limit }) { return { objects: [...this.map.keys()].filter((k) => k.startsWith(prefix)).slice(0, limit).map((key) => ({ key })) }; }
}

const KEY = 'reports-secret-reports-secret';
const ID = '0123456789abcdef0123456789abcdef';
const NOW = new Date('2026-12-29T10:00:00Z');
const REPORT = { version: '0.9.0-beta.2.2', platform: 'windows-x64', system: 'Windows 11 (build 22631)', where: 'Aestra.exe+0x1a2b3', plugin: '', details: 'Memory: 16 GB', log: 'last line', note: '', dump: 'TURNUA==' };

const setup = () => ({ REPORTS: new FakeBucket(), RELEASES: new FakeBucket(), UPLOAD_KEY: 'upload-secret-upload-secret', REPORTS_KEY: KEY });
const put = (body, id = ID, headers = {}) => {
  const text = typeof body === 'string' ? body : JSON.stringify(body);
  return new Request(`https://update.aestra.studio/reports/${id}`, { method: 'PUT', body: text, headers: { 'content-length': String(Buffer.byteLength(text)), 'cf-connecting-ip': '203.0.113.7', ...headers } });
};
const get = (path, key) => new Request(`https://update.aestra.studio${path}`, { headers: key ? { authorization: `Bearer ${key}` } : {} });

/** Runs @p body with fetch replaced; returns what would have gone to Discord. */
async function withDiscord(body) {
  const sent = [];
  const real = globalThis.fetch;
  globalThis.fetch = async (url, init) => { sent.push({ url, ...JSON.parse(init.body) }); return new Response(null, { status: 204 }); };
  try { await body(); } finally { globalThis.fetch = real; }
  return sent;
}

test('anyone can send a report; only the owner can read it', async () => {
  const env = setup();
  assert.equal((await handleReports(put(REPORT), env, undefined, false, NOW)).status, 200);
  const path = `/reports/2026-12-29/${ID}`;
  for (const key of [undefined, 'wrong-wrong-wrong-wrong', env.UPLOAD_KEY]) {
    assert.equal((await worker.fetch(get(path, key), env)).status, 401, String(key));
    assert.equal((await worker.fetch(get('/reports?day=2026-12-29', key), env)).status, 401, String(key));
  }
  assert.deepEqual(await (await worker.fetch(get(path, KEY), env)).json(), REPORT);
  assert.deepEqual(await (await worker.fetch(get('/reports?day=2026-12-29', KEY), env)).json(), { reports: [`2026-12-29/${ID}`] });
});

test('without a REPORTS_KEY nobody can read, not even with an empty one', async () => {
  const env = { ...setup(), REPORTS_KEY: undefined };
  await handleReports(put(REPORT), env, undefined, false, NOW);
  assert.equal((await worker.fetch(get(`/reports/2026-12-29/${ID}`), env)).status, 401);
  assert.equal((await worker.fetch(new Request(`https://update.aestra.studio/reports/2026-12-29/${ID}`, { headers: { authorization: 'Bearer ' } }), env)).status, 401);
});

test('sending the same report again stores it once, tells Discord once and never replaces it', async () => {
  const env = { ...setup(), REPORTS_WEBHOOK: 'https://discord.invalid/hook' };
  const sent = await withDiscord(async () => {
    await handleReports(put(REPORT), env, undefined, false, NOW);
    assert.equal((await handleReports(put({ ...REPORT, log: 'something else' }), env, undefined, false, NOW)).status, 200);
  });
  assert.equal(sent.length, 1);
  assert.equal(JSON.parse(env.REPORTS.map.get(`2026-12-29/${ID}`)).log, 'last line');
});

test('Discord gets one plain line: no log, no dump, no mention, no link, no sender', async () => {
  const env = { ...setup(), REPORTS_WEBHOOK: 'https://discord.invalid/hook' };
  const sent = await withDiscord(() => handleReports(put({ ...REPORT, where: '@everyone\n[x](https://evil.example)', plugin: 'Vital `**' }), env, undefined, false, NOW));
  const { content, allowed_mentions } = sent[0];
  assert.doesNotMatch(content, /@|\n|https?:|\[|`|last line|TURNUA|203\.0\.113/);
  assert.match(content, /0\.9\.0-beta\.2\.2.*Windows 11.*Vital/);
  assert.deepEqual(allowed_mentions, { parse: [] });
  assert.doesNotMatch(env.REPORTS.map.get(`2026-12-29/${ID}`), /203\.0\.113/);
});

test('a report is kept when Discord is down or the line limit is reached', async () => {
  const env = { ...setup(), REPORTS_WEBHOOK: 'https://discord.invalid/hook' };
  const real = globalThis.fetch;
  globalThis.fetch = async () => { throw new Error('down'); };
  try { assert.equal((await handleReports(put(REPORT), env, undefined, false, NOW)).status, 200); } finally { globalThis.fetch = real; }
  env.REPORT_LINES = { limit: async () => ({ success: false }) };
  const sent = await withDiscord(() => handleReports(put(REPORT, 'f'.repeat(32)), env, undefined, false, NOW));
  assert.equal(sent.length, 0);
  assert.equal(env.REPORTS.map.size, 2);
});

test('floods stop: per sender, by size, and for the whole day', async () => {
  const env = setup();
  const keys = [];
  env.REPORT_SENDERS = { limit: async ({ key }) => { keys.push(key); return { success: false }; } };
  assert.equal((await handleReports(put(REPORT), env, undefined, false, NOW)).status, 429);
  assert.deepEqual(keys, ['203.0.113.7']);
  delete env.REPORT_SENDERS;
  assert.equal((await handleReports(put(REPORT, ID, { 'content-length': String(5 * 1024 * 1024) }), env, undefined, false, NOW)).status, 413);
  for (let i = 0; i < 500; i++) env.REPORTS.map.set(`2026-12-29/${i}`, '{}');
  assert.equal((await handleReports(put(REPORT), env, undefined, false, NOW)).status, 503);
  assert.equal((await handleReports(put(REPORT), env, undefined, false, new Date('2026-12-30T00:00:01Z'))).status, 200);
});

test('only a report gets in, and only the fields we know', () => {
  assert.equal(cleanReport({ ...REPORT, extra: 'x' }).extra, undefined);
  for (const bad of [null, [], 'x', {}, { ...REPORT, version: '<b>' }, { ...REPORT, platform: 'amiga' }, { ...REPORT, log: 5 }, { ...REPORT, where: 'x'.repeat(201) }, { ...REPORT, dump: 'not base64!' }])
    assert.equal(cleanReport(bad), null, JSON.stringify(bad)?.slice(0, 80));
});

test('odd paths and methods do not reach the bucket', async () => {
  const env = setup();
  for (const id of ['x', '..%2fsecret', `${ID}/more`, ID.toUpperCase()]) assert.equal((await handleReports(put(REPORT, id), env, undefined, false, NOW)).status, 404, id);
  assert.equal((await handleReports(put('{'), env, undefined, false, NOW)).status, 400);
  assert.equal((await worker.fetch(new Request(`https://update.aestra.studio/reports/${ID}`, { method: 'DELETE' }), env)).status, 405);
  assert.equal((await worker.fetch(get('/reports?day=../', KEY), env)).status, 400);
  assert.equal(env.REPORTS.map.size, 0);
  assert.equal(await handleReports(get('/stable/windows-x64/latest.json'), env, undefined, false, NOW), null);
});

test('a report without a place or a system still makes a line', () => {
  assert.match(lineFor(cleanReport({ version: '0.9.0', platform: 'linux-x64' }), '2026-12-29', ID), /closed on linux-x64, in unknown place\./);
});
