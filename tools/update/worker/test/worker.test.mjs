// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
import assert from 'node:assert/strict';
import { createHash, generateKeyPairSync, sign as edSign } from 'node:crypto';
import test from 'node:test';
import worker, { parseDownloadRoute, parseRoute, parseToolRoute } from '../src/index.mjs';

class FakeR2 {
  constructor() { this.objects = new Map(); this.sums = new Map(); this.etags = new Map(); this.writes = 0; }
  async put(key, body, opts) {
    const bytes = typeof body === 'string' ? Buffer.from(body) : Buffer.from(await new Response(body).arrayBuffer());
    // Like R2: a given sha256 must match the bytes (BadDigest, code 10037), and the condition check and the write happen
    // together, so racing creates or updates cannot both win.
    if (opts?.sha256 && createHash('sha256').update(bytes).digest('hex') !== opts.sha256)
      throw new Error('put: The SHA-256 checksum you specified did not match what we received. (10037)');
    if (opts?.onlyIf?.get?.('if-none-match') === '*' && this.objects.has(key)) return null;
    if (opts?.onlyIf?.etagMatches !== undefined && this.etags.get(key) !== opts.onlyIf.etagMatches) return null;
    this.objects.set(key, bytes);
    this.etags.set(key, `e${++this.writes}`);
    if (opts?.sha256) this.sums.set(key, Buffer.from(opts.sha256, 'hex')); else this.sums.delete(key);
    return this.meta(key);
  }
  meta(key) {
    const b = this.objects.get(key);
    const sum = this.sums.get(key);
    const etag = this.etags.get(key);
    return { size: b.length, etag, httpEtag: `"${etag}"`, checksums: sum ? { sha256: sum.buffer.slice(sum.byteOffset, sum.byteOffset + sum.length) } : {} };
  }
  async head(key) {
    return this.objects.has(key) ? this.meta(key) : null;
  }
  async get(key, opts) {
    const b = this.objects.get(key);
    if (!b) return null;
    const r = opts?.range?.get?.('range')?.match(/bytes=(\d+)-(\d*)/);
    if (r) {
      const offset = Number(r[1]);
      const end = r[2] ? Number(r[2]) : b.length - 1;
      return { ...this.meta(key), body: b.subarray(offset, end + 1), range: { offset, length: end - offset + 1 } };
    }
    return { ...this.meta(key), body: new Response(b).body };
  }
}

// Workers' crypto.DigestStream (not in Node): a WritableStream whose `digest` resolves to the hash of what was written.
if (!globalThis.crypto.DigestStream) {
  globalThis.crypto.DigestStream = class extends WritableStream {
    constructor(algorithm) {
      const h = createHash(algorithm.replace('-', '').toLowerCase());
      let done;
      const digest = new Promise((resolve) => { done = resolve; });
      super({ write(chunk) { h.update(chunk); }, close() { const d = h.digest(); done(d.buffer.slice(d.byteOffset, d.byteOffset + d.length)); } });
      this.digest = digest;
    }
  };
}
class FakeKV {
  constructor() { this.map = new Map(); }
  async get(key) { return this.map.get(key) ?? null; }
  async put(key, value) { this.puts = (this.puts ?? 0) + 1; this.map.set(key, value); }
}

const FOUNDER = 'aef_0123456789abcdef0123456789abcdef';
const hash = (t) => createHash('sha256').update(t).digest('hex');

// A stand-in for the update signing key (the real one lives only in CI).
const SIGNING = generateKeyPairSync('ed25519');
const PUBLIC_HEX = SIGNING.publicKey.export({ format: 'der', type: 'spki' }).subarray(-32).toString('hex');
const OTHER = generateKeyPairSync('ed25519');

function setup() {
  const env = { RELEASES: new FakeR2(), FOUNDERS: new FakeKV(), UPLOAD_KEY: 'upload-secret-upload-secret', UPDATE_PUBLIC_KEY: PUBLIC_HEX };
  env.FOUNDERS.map.set(hash(FOUNDER), JSON.stringify({ name: 'test' }));
  return env;
}
const sha = (body) => createHash('sha256').update(body).digest('hex');
const req = (method, path, headers = {}, body) =>
  new Request(`https://update.aestra.studio${path}`, { method, headers: body ? { 'content-length': String(Buffer.byteLength(body)), ...headers } : headers, body });
// An upload as publish.sh / publish_installer.sh send it: with the file's SHA-256.
const upload = (path, body, headers = {}) => req('PUT', path, { ...up, 'x-aestra-sha256': sha(body), ...headers }, body);
const up = { authorization: 'Bearer upload-secret-upload-secret' };

function feed(channel, platform, name, size) {
  const payload = JSON.stringify({ schema: 1, channel, platform, version: '0.8.2', url: `https://update.aestra.studio/${channel}/${platform}/${name}`, sha256: 'a'.repeat(64), size });
  return JSON.stringify({ payload, signature: 'b'.repeat(128) });
}

test('routes are exactly channel/platform/file', () => {
  assert.deepEqual(parseRoute('/stable/windows-x64/latest.json')?.key, 'stable/windows-x64/latest.json');
  for (const bad of ['/', '/stable', '/stable/windows-x64', '/beta/windows-x64/a.zip', '/stable/amiga/a.zip', '/stable/windows-x64/../a.zip', '/stable/windows-x64/.hidden', '/stable/windows-x64/a/b', '/stable/windows-x64/' + 'x'.repeat(200)])
    assert.equal(parseRoute(bad), null, bad);
});

test('stable is public, early is founders only', async () => {
  const env = setup();
  await env.RELEASES.put('stable/windows-x64/Aestra-1.zip', 'PKzip');
  await env.RELEASES.put('early/windows-x64/Aestra-2.zip', 'PKearly');
  assert.equal((await worker.fetch(req('GET', '/stable/windows-x64/Aestra-1.zip'), env)).status, 200);
  assert.equal((await worker.fetch(req('GET', '/early/windows-x64/Aestra-2.zip'), env)).status, 401);
  assert.equal((await worker.fetch(req('GET', '/early/windows-x64/Aestra-2.zip', { authorization: 'Bearer wrong-wrong-wrong-wrong' }), env)).status, 401);
  assert.equal((await worker.fetch(req('GET', '/early/windows-x64/Aestra-2.zip', { authorization: `Bearer ${FOUNDER}` }), env)).status, 200);
  assert.equal((await worker.fetch(req('GET', '/early/windows-x64/missing.zip', { authorization: `Bearer ${FOUNDER}` }), env)).status, 404);
});

test('a revoked or removed founder loses access at once', async () => {
  const env = setup();
  await env.RELEASES.put('early/windows-x64/Aestra-2.zip', 'x');
  const h = { authorization: `Bearer ${FOUNDER}` };
  env.FOUNDERS.map.set(hash(FOUNDER), JSON.stringify({ revoked: true }));
  assert.equal((await worker.fetch(req('GET', '/early/windows-x64/Aestra-2.zip', h), env)).status, 401);
  env.FOUNDERS.map.delete(hash(FOUNDER));
  assert.equal((await worker.fetch(req('GET', '/early/windows-x64/Aestra-2.zip', h), env)).status, 401);
});

test('early is never cached, stable is', async () => {
  const env = setup();
  await env.RELEASES.put('stable/windows-x64/latest.json', '{}');
  await env.RELEASES.put('stable/windows-x64/Aestra-1.zip', 'x');
  await env.RELEASES.put('early/windows-x64/latest.json', '{}');
  assert.match((await worker.fetch(req('GET', '/stable/windows-x64/latest.json'), env)).headers.get('cache-control'), /max-age=300/);
  assert.match((await worker.fetch(req('GET', '/stable/windows-x64/Aestra-1.zip'), env)).headers.get('cache-control'), /immutable/);
  assert.match((await worker.fetch(req('GET', '/early/windows-x64/latest.json', { authorization: `Bearer ${FOUNDER}` }), env)).headers.get('cache-control'), /no-store/);
});

test('a download can resume with a Range request', async () => {
  const env = setup();
  await env.RELEASES.put('stable/windows-x64/Aestra-1.zip', '0123456789');
  const r = await worker.fetch(req('GET', '/stable/windows-x64/Aestra-1.zip', { range: 'bytes=4-' }), env);
  assert.equal(r.status, 206);
  assert.equal(r.headers.get('content-range'), 'bytes 4-9/10');
  assert.equal(await r.text(), '456789');
});

test('only CI can upload, and a feed must describe a package that is there', async () => {
  const env = setup();
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/Aestra-1.zip', {}, 'PKzip'), env)).status, 401);
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/Aestra-1.zip', { authorization: 'Bearer nope' }, 'PKzip'), env)).status, 401);
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/Aestra-1.zip', up, 'PKzip'), env)).status, 400, 'no SHA-256');
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/Aestra-1.zip', { ...up, 'x-aestra-sha256': sha('other') }, 'PKzip'), env)).status, 400, 'wrong SHA-256');
  assert.equal((await worker.fetch(upload('/stable/windows-x64/Aestra-1.zip', 'PKzip'), env)).status, 200);

  const good = feed('stable', 'windows-x64', 'Aestra-1.zip', 5);
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/latest.json', up, feed('stable', 'windows-x64', 'Aestra-1.zip', 999)), env)).status, 409, 'size differs');
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/latest.json', up, feed('stable', 'windows-x64', 'Nope.zip', 5)), env)).status, 409, 'package missing');
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/latest.json', up, feed('early', 'windows-x64', 'Aestra-1.zip', 5)), env)).status, 409, 'wrong channel');
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/latest.json', up, 'not json'), env)).status, 400);
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/latest.json', up, JSON.stringify({ payload: '{}', signature: 'short' })), env)).status, 400);
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/latest.json', up, good), env)).status, 200);
  assert.equal(await (await worker.fetch(req('GET', '/stable/windows-x64/latest.json'), env)).text(), good);
});

test('upload with no key configured is refused, odd methods are refused', async () => {
  const env = setup();
  env.UPLOAD_KEY = '';
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/a.zip', { authorization: 'Bearer ' }, 'x'), env)).status, 401);
  assert.equal((await worker.fetch(req('DELETE', '/stable/windows-x64/a.zip', up), setup())).status, 405);
  assert.equal((await worker.fetch(req('GET', '/robots.txt'), env)).status, 404);
});

test('a founder read is noted once a day: day, platform, last package; nobody else is noted', async () => {
  const env = setup();
  const auth = { authorization: `Bearer ${FOUNDER}` };
  await env.RELEASES.put('early/linux-x64/Aestra-9.tar.gz', 'pkg');
  await env.RELEASES.put('early/linux-x64/latest.json', feed('early', 'linux-x64', 'Aestra-9.tar.gz', 3));
  const today = new Date().toISOString().slice(0, 10);
  const seen = () => JSON.parse(env.FOUNDERS.map.get(`seen:${hash(FOUNDER)}`) ?? 'null');

  // No key, a wrong key and the public channel leave no record.
  await worker.fetch(req('GET', '/early/linux-x64/latest.json'), env);
  await worker.fetch(req('GET', '/early/linux-x64/latest.json', { authorization: 'Bearer wrong-wrong-wrong-wrong' }), env);
  await env.RELEASES.put('stable/linux-x64/Aestra-1.tar.gz', 'pkg');
  await worker.fetch(req('GET', '/stable/linux-x64/Aestra-1.tar.gz', auth), env);
  assert.equal(seen(), null);
  assert.equal(env.FOUNDERS.puts ?? 0, 0);

  // The update check is noted, and checking again the same day writes nothing.
  assert.equal((await worker.fetch(req('GET', '/early/linux-x64/latest.json', auth), env)).status, 200);
  assert.deepEqual(seen(), { first: today, last: today, platform: 'linux-x64', package: '' });
  await worker.fetch(req('GET', '/early/linux-x64/latest.json', auth), env);
  assert.equal(env.FOUNDERS.puts, 1);

  // Fetching a package records which one; a later update check keeps it.
  await worker.fetch(req('GET', '/early/linux-x64/Aestra-9.tar.gz', auth), env);
  assert.equal(seen().package, 'Aestra-9.tar.gz');
  await worker.fetch(req('GET', '/early/linux-x64/latest.json', auth), env);
  assert.equal(seen().package, 'Aestra-9.tar.gz');
  assert.equal(env.FOUNDERS.puts, 2);

  // A revoked founder is refused and not noted again.
  env.FOUNDERS.map.set(hash(FOUNDER), JSON.stringify({ name: 'test', revoked: true }));
  assert.equal((await worker.fetch(req('GET', '/early/linux-x64/latest.json', auth), env)).status, 401);
  assert.equal(env.FOUNDERS.puts, 2);
});

test('counting never fails the request', async () => {
  const env = setup();
  env.FOUNDERS.put = async () => { throw new Error('kv down'); };
  await env.RELEASES.put('early/linux-x64/Aestra-9.tar.gz', 'pkg');
  const res = await worker.fetch(req('GET', '/early/linux-x64/Aestra-9.tar.gz', { authorization: `Bearer ${FOUNDER}` }), env);
  assert.equal(res.status, 200);
});

test('tool routes are exactly tools/<tool>/<version>/<file>', () => {
  assert.equal(parseToolRoute('/tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl')?.key,
    'tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl');
  for (const bad of ['/tools', '/tools/deep-filter', '/tools/deep-filter/0.5.6', '/tools/Deep/0.5.6/a', '/tools/deep-filter/latest/a',
    '/tools/deep-filter/0.5.6/../a', '/tools/deep-filter/0.5.6/.hidden', '/tools/deep-filter/0.5.6/a/b', '/other/deep-filter/0.5.6/a',
    '/tools/deep-filter/0.5.6/' + 'x'.repeat(200)])
    assert.equal(parseToolRoute(bad), null, bad);
  // The channel routes are not tool routes and the other way round.
  assert.equal(parseRoute('/tools/deep-filter/0.5.6/a'), null);
  assert.equal(parseToolRoute('/stable/windows-x64/a.zip'), null);
});

test('a tool is public: no founder key, no auth, Range works, and nothing is counted', async () => {
  const env = setup();
  await env.RELEASES.put('tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl', 'ELF-bytes-here');
  const path = '/tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl';
  const full = await worker.fetch(req('GET', path), env);
  assert.equal(full.status, 200);
  assert.equal(await full.text(), 'ELF-bytes-here');
  assert.match(full.headers.get('cache-control'), /no-cache/, 'a tool corrected at its URL reaches browsers');
  assert.equal((await worker.fetch(req('HEAD', path), env)).headers.get('content-length'), '14');
  const part = await worker.fetch(req('GET', path, { range: 'bytes=4-8' }), env);
  assert.equal(part.status, 206);
  assert.equal(await part.text(), 'bytes');
  assert.equal(env.FOUNDERS.puts ?? 0, 0, 'a tool download writes no usage record');
  assert.equal((await worker.fetch(req('GET', '/tools/deep-filter/0.5.6/missing'), env)).status, 404);
});

test('only the owner can put a tool, and it never touches the update feeds', async () => {
  const env = setup();
  const path = '/tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl';
  assert.equal((await worker.fetch(req('PUT', path, {}, 'ELF'), env)).status, 401);
  assert.equal((await worker.fetch(req('PUT', path, { authorization: 'Bearer wrong-wrong-wrong-wrong' }, 'ELF'), env)).status, 401);
  assert.equal((await worker.fetch(req('PUT', path, up, 'ELF'), env)).status, 200);
  assert.equal([...env.RELEASES.objects.keys()].join(), 'tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl');
  assert.equal((await worker.fetch(req('POST', path), env)).status, 405);
  assert.equal((await worker.fetch(req('PUT', '/tools/deep-filter/latest/x', up, 'ELF'), env)).status, 404);
});

test('a content pack is public, resumable, and published once by the owner', async () => {
  const env = setup();
  const path = '/packs/demo-song/1.0.0/demo-song-1.0.0.tar.gz';
  const sha = async (t) => Buffer.from(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(t))).toString('hex');
  const put = async (body, headers = up) => (await worker.fetch(req('PUT', path, { ...headers, 'x-aestra-sha256': await sha(body) }, body), env)).status;
  assert.equal(await put('songs', {}), 401);
  assert.equal((await worker.fetch(req('PUT', path, up, 'songs'), env)).status, 400);
  assert.equal(await put('songs'), 200);
  assert.equal(await put('songs'), 200);
  assert.equal(await put('other'), 409);
  const got = await worker.fetch(req('GET', path), env);
  assert.equal(await got.text(), 'songs');
  assert.match(got.headers.get('cache-control'), /immutable/);
  assert.equal((await worker.fetch(req('GET', path, { range: 'bytes=2-' }), env)).status, 206);
  for (const bad of ['/packs/demo-song/latest/a', '/packs/demo-song/1.0.0/../a', '/packs/demo-song/1.0.0/a.json', '/packs/demo-song'])
    assert.equal((await worker.fetch(req('GET', bad), env)).status, 404, bad);
});

// ── Public downloads (the website's buttons) and the edge cache ──────────────────────────────────────────────────────

const SETUP = 'Aestra-0.9.0-beta.1-windows-x64-setup.exe';
const APPIMAGE = 'Aestra-0.9.0-beta.1-linux-x64.AppImage';
// installer.json as publish_installer.sh sends it: the pointer as a payload string, signed.
const signed = (doc, key = SIGNING.privateKey) => {
  const payload = JSON.stringify(doc);
  return JSON.stringify({ payload, signature: edSign(null, Buffer.from(payload), key).toString('hex') });
};
// Each publish signs its own time, as publish_installer.sh does, so no two pointers are the same.
let clock = Math.floor(Date.now() / 1000) - 600;
const pointer = (file, size, version = '0.9.0-beta.1', sum = sha('MZ!'), extra = {}) =>
  signed({ schema: 1, kind: 'installer', platform: 'windows-x64', version, file, size, sha256: sum, signed_at: ++clock, ...extra });
const liveSignature = async (env, platform = 'windows-x64') =>
  JSON.parse(env.RELEASES.objects.get(`stable/${platform}/installer.json`).toString()).signature;

test('download routes are /download/<windows|linux> and nothing else', () => {
  assert.equal(parseDownloadRoute('/download/windows'), 'windows-x64');
  assert.equal(parseDownloadRoute('/download/linux'), 'linux-x64');
  assert.equal(parseDownloadRoute('/download/linux-x64'), 'linux-x64');
  for (const bad of ['/download', '/download/macos', '/download/toString', '/download/__proto__', '/download/windows/x', '/downloads/windows'])
    assert.equal(parseDownloadRoute(bad), null, bad);
});

test('before an installer is named, the download link says so', async () => {
  const env = setup();
  const r = await worker.fetch(req('GET', '/download/windows'), env);
  assert.equal(r.status, 404);
  assert.equal((await worker.fetch(req('POST', '/download/windows'), env)).status, 405);
});

test('CI names the newest installer, and the download link follows it', async () => {
  const env = setup();
  const put = (path, body, headers) => worker.fetch(path.endsWith('.json') ? req('PUT', path, { ...up, ...headers }, body) : upload(path, body, headers), env);
  // The installer must be there first, at the size the pointer claims.
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3))).status, 409, 'installer missing');
  assert.equal((await put(`/stable/windows-x64/${SETUP}`, 'MZ!')).status, 200);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 99))).status, 409, 'size differs');
  // Only an installer's own name, for this platform, with its version in it.
  assert.equal((await put('/stable/windows-x64/installer.json', pointer('Aestra-0.9.0-beta.1-windows-x64.zip', 3))).status, 400);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(APPIMAGE, 3))).status, 400);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3, '1.0.0'))).status, 400);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3, '0.9.0'))).status, 400, 'the whole version, not a part of it');
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3, 'beta.1'))).status, 400);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3, undefined, 'c'.repeat(64)))).status, 409, 'the SHA-256 must be the stored file\'s');
  assert.equal((await put('/stable/windows-x64/installer.json', 'not json')).status, 400);
  // Only the update signing key can name an installer: not another key, not an unsigned or altered pointer, and not
  // a pointer signed for the other platform or without its kind (so no feed signature fits either).
  const good = { schema: 1, kind: 'installer', platform: 'windows-x64', version: '0.9.0-beta.1', file: SETUP, size: 3, sha256: sha('MZ!'), signed_at: ++clock };
  assert.equal((await put('/stable/windows-x64/installer.json', signed(good, OTHER.privateKey))).status, 403);
  assert.equal((await put('/stable/windows-x64/installer.json', JSON.stringify({ payload: JSON.stringify(good), signature: 'a'.repeat(128) }))).status, 403);
  const altered = JSON.parse(signed(good));
  altered.payload = altered.payload.replace('"size":3', '"size":4');
  assert.equal((await put('/stable/windows-x64/installer.json', JSON.stringify(altered))).status, 403);
  assert.equal((await put('/stable/windows-x64/installer.json', signed({ ...good, platform: 'linux-x64' }))).status, 400);
  assert.equal((await put('/stable/windows-x64/installer.json', signed({ ...good, kind: undefined }))).status, 400);
  const noKey = setup();
  noKey.UPDATE_PUBLIC_KEY = '';
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/installer.json', up, signed(good)), noKey)).status, 403, 'no key configured: refused');
  assert.equal((await put('/early/windows-x64/installer.json', pointer(SETUP, 3))).status, 409, 'never on early');
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/installer.json', {}, pointer(SETUP, 3)), env)).status, 401);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3))).status, 200);

  const r = await worker.fetch(req('GET', '/download/windows'), env);
  assert.equal(r.status, 302);
  assert.equal(r.headers.get('location'), `/stable/windows-x64/${SETUP}`);
  assert.match(r.headers.get('cache-control'), /max-age=300/);
  assert.equal((await worker.fetch(req('GET', '/download/linux'), env)).status, 404, 'Linux has none yet');

  // A stale re-run, or an old signed pointer sent again, cannot move the link back to an older build. Going back on
  // purpose is signed too: over the exact live pointer it names, and only soon after it was signed.
  const OLD = 'Aestra-0.9.0-beta.0-windows-x64-setup.exe';
  assert.equal((await put(`/stable/windows-x64/${OLD}`, 'MZ0')).status, 200);
  const older = pointer(OLD, 3, '0.9.0-beta.0', sha('MZ0'));
  const now = Math.floor(Date.now() / 1000);
  const link = async () => (await worker.fetch(req('GET', '/download/windows'), env)).headers.get('location');
  const back = (extra) => pointer(OLD, 3, '0.9.0-beta.0', sha('MZ0'), extra);
  const liveSig = await liveSignature(env);
  assert.equal((await put('/stable/windows-x64/installer.json', older)).status, 409);
  assert.equal((await put('/stable/windows-x64/installer.json', older, { 'x-aestra-rollback': '1' })).status, 409, 'an unsigned rollback header does nothing');
  assert.equal((await put('/stable/windows-x64/installer.json', back({ rollback_from: '0.9.0-beta.2', rollback_from_signature: liveSig, signed_at: now }))).status, 409, 'signed over another version');
  assert.equal((await put('/stable/windows-x64/installer.json', back({ rollback_from: '0.9.0-beta.1', rollback_from_signature: 'f'.repeat(128), signed_at: now }))).status, 409, 'signed over another pointer');
  assert.equal(await link(), `/stable/windows-x64/${SETUP}`);
  const original = JSON.stringify(JSON.parse(env.RELEASES.objects.get('stable/windows-x64/installer.json').toString()));
  const originalEnvelope = JSON.stringify((({ payload, signature }) => ({ payload, signature }))(JSON.parse(original)));
  assert.equal((await put('/stable/windows-x64/installer.json', originalEnvelope)).status, 200, 'the live pointer again: a retry');
  const rollback = back({ rollback_from: '0.9.0-beta.1', rollback_from_signature: liveSig, signed_at: now });
  assert.equal((await put('/stable/windows-x64/installer.json', rollback)).status, 200);
  assert.equal(await link(), `/stable/windows-x64/${OLD}`);
  assert.equal((await put('/stable/windows-x64/installer.json', rollback)).status, 200, 'the same rollback again, already live: a retry');
  // The original beta.1 pointer, saved and sent again, would make the rollback fit again: it is refused as older.
  assert.equal((await put('/stable/windows-x64/installer.json', originalEnvelope)).status, 409, 'an earlier pointer cannot be sent again');
  assert.equal(await link(), `/stable/windows-x64/${OLD}`);
  clock = now; // the next pointers are signed after the rollback
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3))).status, 200, 'forward again, to the same version');
  assert.equal((await put('/stable/windows-x64/installer.json', rollback)).status, 409, 'a used rollback cannot be replayed, even within its hour');
  assert.equal(await link(), `/stable/windows-x64/${SETUP}`);
  const NEXT = 'Aestra-0.9.0-beta.2-windows-x64-setup.exe';
  assert.equal((await put(`/stable/windows-x64/${NEXT}`, 'MZ2')).status, 200);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(NEXT, 3, '0.9.0-beta.2', sha('MZ2')))).status, 200);
  assert.equal((await put('/stable/windows-x64/installer.json', rollback)).status, 409, 'nor over a later release');
  assert.equal(await link(), `/stable/windows-x64/${NEXT}`);
  assert.equal((await put('/stable/windows-x64/installer.json', pointer(SETUP, 3, '0.9.0-beta.1', sha('MZ!'), { rollback_from: '0.9.0-beta.2', rollback_from_signature: await liveSignature(env), signed_at: ++clock }))).status, 200);

  // The pointer is public and short-lived; the installer is public, immutable and arrives under its own name.
  const p = await worker.fetch(req('GET', '/stable/windows-x64/installer.json'), env);
  assert.match(p.headers.get('cache-control'), /max-age=300/);
  assert.equal(p.headers.get('content-disposition'), null);
  const stored = JSON.parse(await p.text());
  assert.equal(stored.file, SETUP);
  assert.equal(stored.version, '0.9.0-beta.1');
  assert.match(stored.signature, /^[0-9a-f]{128}$/, 'the signed envelope is kept for anyone to check');
  const f = await worker.fetch(req('GET', `/stable/windows-x64/${SETUP}`), env);
  assert.equal(f.status, 200);
  assert.match(f.headers.get('cache-control'), /immutable/);
  assert.equal(f.headers.get('content-disposition'), `attachment; filename="${SETUP}"`);
});

class FakeCache {
  constructor() { this.entries = new Map(); this.puts = 0; }
  async match(request) {
    const hit = this.entries.get(new URL(request.url).toString());
    if (!hit) return undefined;
    const res = new Response(hit.body, { status: 200, headers: hit.headers });
    res.headers.set('cf-cache-status', 'HIT');
    return res;
  }
  async put(request, response) {
    assert.equal([...request.headers.keys()].length, 0, 'what is stored carries no request headers');
    this.puts += 1;
    this.entries.set(new URL(request.url).toString(), { body: await response.arrayBuffer(), headers: new Headers(response.headers) });
  }
}

async function withCache(fn) {
  const before = globalThis.caches;
  const cache = new FakeCache();
  globalThis.caches = { default: cache };
  try { await fn(cache); } finally { globalThis.caches = before; }
}

function ctx() {
  const waits = [];
  return { waitUntil: (p) => waits.push(p), done: () => Promise.all(waits) };
}

test('a published stable file never changes: the same bytes again succeed, different bytes are refused', async () => {
  const env = setup();
  const put = (path, body) => worker.fetch(path.startsWith('/stable/') ? upload(path, body) : req('PUT', path, up, body), env);
  assert.equal((await put(`/stable/windows-x64/${SETUP}`, 'MZ-first')).status, 200);
  const again = await put(`/stable/windows-x64/${SETUP}`, 'MZ-first');
  assert.equal(again.status, 200, 'a re-run of the publish job can finish a part-way release');
  assert.equal((await put(`/stable/windows-x64/${SETUP}`, 'MZ-other')).status, 409);
  assert.equal((await put(`/stable/windows-x64/${SETUP}`, 'MZ-firstX')).status, 409, 'a different size too');
  assert.equal(env.RELEASES.objects.get(`stable/windows-x64/${SETUP}`).toString(), 'MZ-first');
  // A file stored before R2 kept its SHA-256 is hashed from the bucket: the same bytes succeed, different ones do not.
  await env.RELEASES.put('stable/windows-x64/Aestra-0.1.0-windows-x64.zip', 'legacy');
  assert.equal((await put('/stable/windows-x64/Aestra-0.1.0-windows-x64.zip', 'legacy')).status, 200);
  assert.equal((await put('/stable/windows-x64/Aestra-0.1.0-windows-x64.zip', 'legacX')).status, 409);
  assert.equal(env.RELEASES.objects.get('stable/windows-x64/Aestra-0.1.0-windows-x64.zip').toString(), 'legacy');
  // A wrong SHA-256 is the uploader's mistake (400); any other failure to store is worth retrying (503).
  const broken = setup();
  broken.RELEASES.put = async () => { throw new Error('put: We encountered an internal error. Please try again. (10001)'); };
  assert.equal((await worker.fetch(upload(`/stable/windows-x64/${SETUP}`, 'MZ'), broken)).status, 503);
  // Two uploads racing for a new name: exactly one is stored, the other is refused, and the stored bytes are the winner's.
  const racing = `/stable/linux-x64/${APPIMAGE}`;
  const [a, b] = await Promise.all([put(racing, 'AppImage-A'), put(racing, 'AppImage-B')]);
  assert.deepEqual([a.status, b.status].sort(), [200, 409]);
  assert.equal(env.RELEASES.objects.get(`stable/linux-x64/${APPIMAGE}`).toString(), a.status === 200 ? 'AppImage-A' : 'AppImage-B');
  // Feeds may move on, early files and tools may be replaced as before.
  await env.RELEASES.put('early/windows-x64/Aestra-2.zip', 'a');
  assert.equal((await put('/early/windows-x64/Aestra-2.zip', 'b')).status, 200);
  const tool = '/tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl';
  assert.equal((await put(tool, 'ELF1')).status, 200);
  assert.equal((await put(tool, 'ELF2')).status, 200);
});

test('public files are kept in the edge cache; founder files, feeds and pointers never are', async () => {
  await withCache(async (cache) => {
    const env = setup();
    await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ-setup');
    await env.RELEASES.put('stable/windows-x64/latest.json', '{}');
    await env.RELEASES.put('early/windows-x64/Aestra-2.zip', 'PKearly');

    // First download: from the bucket, then stored. Second: from the cache, the bucket is not read.
    let c = ctx();
    const first = await worker.fetch(req('GET', `/stable/windows-x64/${SETUP}?utm=x`), env, c);
    assert.equal(await first.text(), 'MZ-setup');
    await c.done();
    assert.equal(cache.puts, 1);
    env.RELEASES.get = async () => { throw new Error('the bucket should not be read on a hit'); };
    const second = await worker.fetch(req('GET', `/stable/windows-x64/${SETUP}`), env, ctx());
    assert.equal(second.headers.get('cf-cache-status'), 'HIT');
    assert.equal(await second.text(), 'MZ-setup');

    // Nothing else is stored.
    const env2 = setup();
    await env2.RELEASES.put('stable/windows-x64/latest.json', '{}');
    await env2.RELEASES.put('early/windows-x64/Aestra-2.zip', 'PKearly');
    await env2.RELEASES.put(`stable/linux-x64/${APPIMAGE}`, '0123456789');
    await env2.RELEASES.put('tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl', 'ELF');
    c = ctx();
    await worker.fetch(req('GET', '/tools/deep-filter/0.5.6/deep-filter-0.5.6-x86_64-unknown-linux-musl'), env2, c);
    await worker.fetch(req('GET', '/stable/windows-x64/latest.json'), env2, c);
    await worker.fetch(req('GET', '/early/windows-x64/Aestra-2.zip', { authorization: `Bearer ${FOUNDER}` }), env2, c);
    const part = await worker.fetch(req('GET', `/stable/linux-x64/${APPIMAGE}`, { range: 'bytes=2-' }), env2, c);
    assert.equal(part.status, 206, 'a first Range request is answered from the bucket');
    await worker.fetch(req('HEAD', `/stable/linux-x64/${APPIMAGE}`), env2, c);
    await c.done();
    assert.equal(cache.puts, 1, 'no feed, founder file, tool, partial or HEAD response was stored');
  });
});

test('versions order as the app orders them', async () => {
  const { compareVersions } = await import('../src/index.mjs');
  const order = ['0.8.3-preview.9', '0.8.3-preview.31', '0.8.3-rc.2', '0.8.3-rc.12', '0.8.3', '0.9.0-beta', '0.9.0-beta.1', '0.9.0-beta.2', '0.9.0', '1.0.0'];
  for (let i = 0; i + 1 < order.length; i++) {
    assert.equal(compareVersions(order[i], order[i + 1]), -1, `${order[i]} < ${order[i + 1]}`);
    assert.equal(compareVersions(order[i + 1], order[i]), 1);
  }
  assert.equal(compareVersions('0.9.0-beta.1', '0.9.0-beta.1'), 0);
  // Exact past 2^53, in both orders.
  assert.equal(compareVersions('0.9.0-9007199254740992', '0.9.0-9007199254740993'), -1);
  assert.equal(compareVersions('0.9.0-9007199254740993', '0.9.0-9007199254740992'), 1);
  assert.equal(compareVersions('0.9.0-99999999999999999999', '0.9.0-100000000000000000000'), -1);
  assert.equal(compareVersions('0.9.0-9007199254740993', '0.9.0-9007199254740993'), 0);
  assert.equal(compareVersions('9007199254740992.0.0', '9007199254740993.0.0'), -1);
  assert.equal(compareVersions('0.9007199254740993.0', '0.9007199254740992.0'), 1);
  assert.equal(compareVersions('1.0', '1.0.0'), 0);
});

test('the download link follows only a signed pointer, to the file its signature names', async () => {
  const env = setup();
  await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ!');
  // A pointer left in the bucket some other way (an older Worker accepted any upload-key write) is ignored.
  await env.RELEASES.put('stable/windows-x64/installer.json', JSON.stringify({ schema: 1, version: '0.9.0-beta.1', file: SETUP, size: 3 }));
  assert.equal((await worker.fetch(req('GET', '/download/windows'), env)).status, 404);
  // A signed envelope whose flat fields were edited: the redirect goes by the signed payload.
  const good = JSON.parse(pointer(SETUP, 3));
  await env.RELEASES.put('stable/windows-x64/installer.json', JSON.stringify({ ...good, file: 'Aestra-6.6.6-windows-x64-setup.exe', version: '6.6.6' }));
  assert.equal((await worker.fetch(req('GET', '/download/windows'), env)).headers.get('location'), `/stable/windows-x64/${SETUP}`);
  // Signed for the other platform: ignored.
  await env.RELEASES.put('stable/linux-x64/installer.json', pointer(SETUP, 3));
  assert.equal((await worker.fetch(req('GET', '/download/linux'), env)).status, 404);
  // Nothing is written over a pointer that cannot be verified (its history is lost); once removed, publishing works.
  await env.RELEASES.put('stable/windows-x64/installer.json', JSON.stringify({ schema: 1, version: '9.9.9', file: 'x', size: 1 }));
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/installer.json', up, pointer(SETUP, 3)), env)).status, 409);
  env.RELEASES.objects.delete('stable/windows-x64/installer.json');
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/installer.json', up, pointer(SETUP, 3)), env)).status, 200);
});

test('two pointer uploads at once cannot leave the older one live', async () => {
  const env = setup();
  const NEW = 'Aestra-0.9.0-beta.2-windows-x64-setup.exe';
  await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ!', { sha256: sha('MZ!') });
  await env.RELEASES.put(`stable/windows-x64/${NEW}`, 'MZ2', { sha256: sha('MZ2') });
  const send = (body) => worker.fetch(req('PUT', '/stable/windows-x64/installer.json', up, body), env);
  assert.equal((await send(pointer('Aestra-0.9.0-beta.1-windows-x64-setup.exe', 3))).status, 200);
  // Both read beta.1 as live and pass the version check; the newer one writes first.
  const realPut = env.RELEASES.put.bind(env.RELEASES);
  let release, entered;
  const gate = new Promise((r) => { release = r; });
  const atGate = new Promise((r) => { entered = r; });
  let held = false;
  env.RELEASES.put = async (key, body, opts) => {
    if (!held && key.endsWith('installer.json') && String(body).includes('beta.1')) { held = true; entered(); await gate; }
    return realPut(key, body, opts);
  };
  const again = send(pointer(SETUP, 3)); // the older (same as live) publish, held at its write
  await atGate; // it has passed the version check and is about to write
  assert.equal((await send(pointer(NEW, 3, '0.9.0-beta.2', sha('MZ2')))).status, 200);
  release();
  assert.equal((await again).status, 409, 'the pointer changed under it, so it is refused, not written');
  assert.equal((await worker.fetch(req('GET', '/download/windows'), env)).headers.get('location'), `/stable/windows-x64/${NEW}`);
});

test('the download link stops if the installer no longer matches its signed pointer', async () => {
  const env = setup();
  await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ!', { sha256: sha('MZ!') });
  assert.equal((await worker.fetch(req('PUT', '/stable/windows-x64/installer.json', up, pointer(SETUP, 3)), env)).status, 200);
  assert.equal((await worker.fetch(req('GET', '/download/windows'), env)).status, 302);
  // Replaced behind the Worker's back (an older Worker had no published-once rule): same size, other bytes.
  await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ?', { sha256: sha('MZ?') });
  assert.equal((await worker.fetch(req('GET', '/download/windows'), env)).status, 503);
  await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ?'); // and without a stored checksum
  assert.equal((await worker.fetch(req('GET', '/download/windows'), env)).status, 503);
});

test('a signed rollback expires after an hour', async () => {
  const env = setup();
  const OLD = 'Aestra-0.9.0-beta.0-windows-x64-setup.exe';
  await env.RELEASES.put(`stable/windows-x64/${SETUP}`, 'MZ!', { sha256: sha('MZ!') });
  await env.RELEASES.put(`stable/windows-x64/${OLD}`, 'MZ0', { sha256: sha('MZ0') });
  const now = Math.floor(Date.now() / 1000);
  const send = (body) => worker.fetch(req('PUT', '/stable/windows-x64/installer.json', up, body), env);
  // The live pointer was signed three hours ago, so only the age of the rollback can refuse it.
  assert.equal((await send(pointer(SETUP, 3, '0.9.0-beta.1', sha('MZ!'), { signed_at: now - 10800 }))).status, 200);
  const liveSig = await liveSignature(env);
  const rollback = (at) => pointer(OLD, 3, '0.9.0-beta.0', sha('MZ0'), { rollback_from: '0.9.0-beta.1', rollback_from_signature: liveSig, signed_at: at });
  assert.equal((await send(rollback(now - 7200))).status, 409, 'signed two hours ago');
  assert.equal((await send(rollback(now - 60))).status, 200, 'signed a minute ago');
});
