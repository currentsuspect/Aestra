// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// update.aestra.studio. Serves the signed update feed and the packages it points at, from an R2 bucket.
//
//   GET|HEAD /<channel>/<platform>/latest.json        the signed feed (the app verifies the signature, not this Worker)
//   GET|HEAD /<channel>/<platform>/<package file>     a package (supports Range, so a download can resume)
//   PUT      /<channel>/<platform>/<file>             CI uploads a build (Authorization: Bearer <UPLOAD_KEY>)
//   GET|HEAD /tools/<tool>/<version>/<file>           a helper program Aestra downloads on first use (FD-105: DeepFilterNet's
//                                                     deep-filter). PUBLIC and read-only: no founder key, nothing noted. The app
//                                                     pins each file's SHA-256 in its own code, so this host cannot swap one.
//   PUT      /tools/<tool>/<version>/<file>           the owner uploads one (tools/update/publish_tool.sh), with the UPLOAD_KEY
//   GET|HEAD /packs/<pack>/<version>/<file>           PUBLIC. Sounds and projects fetched on request (the demo song);
//   PUT      /packs/<pack>/<version>/<file>           published once with the UPLOAD_KEY (tools/update/publish_pack.sh)
//   /reports                                          crash reports people chose to send (reports.mjs)
//   GET      /counts                                  totals of downloads and weekly use, for the owner (counts.mjs)
//   GET|HEAD /download/<windows|linux>                PUBLIC. Redirects to the newest installer on `stable` (the website's
//                                                     download buttons point here, so a new build needs no site change)
//   PUT      /stable/<platform>/installer.json        CI names the newest installer (tools/update/publish_installer.sh),
//                                                     signed with the update signing key; the file it names must already
//                                                     be here with the size and SHA-256 it claims
//
// Public `stable` packages and installers are kept in Cloudflare's cache in each data center that serves them, so after
// the first download in a city the rest come from that city, not from the bucket. They are stored once: the same name
// never gets different bytes. Founder files, feeds, pointers and tools are never cached.
//
// Channels: `stable` is public. `early` is for founders: every read needs `Authorization: Bearer <founder key>`; the key
// is hashed here and looked up in the FOUNDERS KV namespace (only hashes are stored, so reading the namespace does not
// reveal anyone's key). A founder who is removed loses access on the next request; nothing is cached for `early`.
//
// Counting testers: each founder read of `early` notes, once a day at most, the day, the platform and the last package
// that key fetched, under `seen:<key hash>` in the same namespace. That is the only usage record: no IP address, no
// machine id, nothing the app did not already send. `founders.py list` reads it back.

import { count, countOf, handleCounts, sourceOf } from './counts.mjs';
import { handleReports } from './reports.mjs';

const CHANNELS = new Set(['stable', 'early']);
const PLATFORMS = new Set(['windows-x64', 'linux-x64', 'macos-arm64']);
const FILE = /^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$/;
const MAX_UPLOAD_BYTES = 200 * 1024 * 1024;
const INSTALLER_POINTER = 'installer.json';
// What a person downloads from the website: the Windows setup and the Linux AppImage. Update packages (.zip, .tar.gz)
// stay what the app fetches.
const INSTALLER_FILE = {
  'windows-x64': /^Aestra-[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?-windows-x64-setup\.exe$/,
  'linux-x64': /^Aestra-[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?-linux-x64\.AppImage$/,
};
// Short names for the website's links; the full platform names work too.
const DOWNLOAD_PLATFORM = { windows: 'windows-x64', linux: 'linux-x64', 'windows-x64': 'windows-x64', 'linux-x64': 'linux-x64' };

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), { status, headers: { 'content-type': 'application/json', 'cache-control': 'no-store' } });

export function parseRoute(pathname) {
  const parts = pathname.split('/').filter(Boolean);
  if (parts.length !== 3) return null;
  const [channel, platform, file] = parts;
  if (!CHANNELS.has(channel) || !PLATFORMS.has(platform) || !FILE.test(file) || file.includes('..')) return null;
  return { channel, platform, file, key: `${channel}/${platform}/${file}` };
}

const TOOL = /^[a-z0-9][a-z0-9-]{0,63}$/;
const VERSION = /^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}$/;

/** /tools/<tool>/<version>/<file> -> a route in the same shape as parseRoute's (R2 key prefix `tools/`), or null. */
export function parseToolRoute(pathname) {
  const parts = pathname.split('/').filter(Boolean);
  if (parts.length !== 4 || parts[0] !== 'tools') return null;
  const [, tool, version, file] = parts;
  if (!TOOL.test(tool) || !VERSION.test(version) || !FILE.test(file) || file.includes('..')) return null;
  return { tool, version, file, isTool: true, key: `tools/${tool}/${version}/${file}` };
}

/** /packs/<pack>/<version>/<file>: sounds and projects the app offers but does not ship. Published once, like a build. */
export function parsePackRoute(pathname) {
  const parts = pathname.split('/').filter(Boolean);
  if (parts.length !== 4 || parts[0] !== 'packs') return null;
  const [, pack, version, file] = parts;
  if (!TOOL.test(pack) || !VERSION.test(version) || !FILE.test(file) || file.includes('..') || file.endsWith('.json')) return null;
  return { pack, version, file, isPack: true, key: `packs/${pack}/${version}/${file}` };
}

/** /download/<windows|linux> -> the platform, or null. */
export function parseDownloadRoute(pathname) {
  const parts = pathname.split('/').filter(Boolean);
  if (parts.length !== 2 || parts[0] !== 'download') return null;
  return Object.hasOwn(DOWNLOAD_PLATFORM, parts[1]) ? DOWNLOAD_PLATFORM[parts[1]] : null;
}

function bearer(req) {
  const h = req.headers.get('authorization') ?? '';
  return h.startsWith('Bearer ') ? h.slice(7).trim() : '';
}

function sameBytes(a, b) {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return diff === 0;
}

async function sha256Hex(text) {
  const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(text));
  return [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

/** The hash of the caller's founder key, or '' when the key is missing, unknown or revoked. */
export async function founderHash(req, env) {
  const token = bearer(req);
  if (token.length < 16 || token.length > 128 || !env.FOUNDERS) return '';
  const hash = await sha256Hex(token);
  const record = await env.FOUNDERS.get(hash);
  if (!record) return '';
  try {
    return JSON.parse(record).revoked !== true ? hash : '';
  } catch {
    return '';
  }
}

export async function isFounder(req, env) {
  return (await founderHash(req, env)) !== '';
}

/**
 * Notes that this founder key was used today. Writes only when something changed (a new day, another platform, a new
 * package), so a tester who checks ten times a day costs one write. A failure here never fails the request.
 */
export async function noteSeen(env, hash, route, now = new Date()) {
  try {
    const key = `seen:${hash}`;
    const day = now.toISOString().slice(0, 10);
    let seen = {};
    try {
      seen = JSON.parse((await env.FOUNDERS.get(key)) ?? '{}') ?? {};
    } catch {
      seen = {};
    }
    const next = { first: seen.first ?? day, last: day, platform: route.platform, package: seen.package ?? '' };
    if (route.file !== 'latest.json') next.package = route.file;
    if (seen.last === next.last && seen.platform === next.platform && seen.package === next.package) return;
    await env.FOUNDERS.put(key, JSON.stringify(next));
  } catch {
    // counting is best effort
  }
}

function isUploader(req, env) {
  return Boolean(env.UPLOAD_KEY) && sameBytes(bearer(req), env.UPLOAD_KEY);
}

/**
 * A file the edge may keep: a stable package or installer. These never change once published (see putOnce), so a
 * cached copy is always the published one. Never a feed or a pointer, never `early`, and never a tool: a tool can be
 * corrected in place at its pinned URL (publish_tool.sh), which a cached copy would hide.
 */
function edgeCacheable(route) {
  if (route.isPack) return true;
  return !route.isTool && route.channel === 'stable' && !route.file.endsWith('.json');
}

const SHA256 = /^[0-9a-f]{64}$/;
/** How long a signed rollback can be used: long enough for one publish, too short to keep for later. */
const ROLLBACK_WINDOW_S = 3600;
const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');

/**
 * Stores a stable package or installer once. The uploader names the file's SHA-256 (header x-aestra-sha256), and R2
 * checks the bytes against it as they are written, so the body streams straight through without being held in memory.
 * Uploading the same file again succeeds (a publish job can be re-run to finish a part-way release); different bytes
 * under a name already published are refused, because Cloudflare's edge may already be serving the first copy. A
 * changed build needs a new version, hence a new file name.
 */
async function putOnce(req, env, key, length) {
  const sha256 = (req.headers.get('x-aestra-sha256') ?? '').toLowerCase();
  if (!SHA256.test(sha256)) return json({ error: 'x-aestra-sha256 header required' }, 400);
  let created;
  try {
    // Create-only, atomically in R2 (If-None-Match: *): of two uploads racing for a new name, exactly one is stored.
    created = await env.RELEASES.put(key, req.body, {
      onlyIf: new Headers({ 'if-none-match': '*' }),
      sha256,
      httpMetadata: { contentType: 'application/octet-stream' },
    });
  } catch (err) {
    // R2 ends the message of its own errors with the code: 10037 is BadDigest, the bytes did not match the SHA-256.
    // Anything else (R2 unavailable, the upload cut off) is worth retrying, so it is a 5xx, not a checksum error.
    if (/\(10037\)\s*$/.test(String(err?.message ?? ''))) return json({ error: 'the bytes do not match x-aestra-sha256' }, 400);
    return json({ error: 'storage write failed, try again' }, 503);
  }
  if (created) return json({ ok: true });
  const existing = await env.RELEASES.head(key);
  if (existing && existing.size === length && (await storedSha256(env, key, existing)) === sha256) return json({ ok: true, unchanged: true });
  return json({ error: 'already published with different bytes: a changed build needs a new version' }, 409);
}

/**
 * The SHA-256 of a stored file, hex. R2 keeps the one it checked on upload; a file stored before that (or by hand) has
 * none, so its bytes are hashed as they stream from the bucket (crypto.DigestStream: nothing is held in memory). Empty
 * when it cannot be worked out, which every caller treats as "not the same file".
 */
async function storedSha256(env, key, object) {
  if (object?.checksums?.sha256) return hex(object.checksums.sha256);
  const DigestStream = globalThis.crypto?.DigestStream;
  if (!DigestStream) return '';
  const body = await env.RELEASES.get(key);
  if (!body?.body) return '';
  const digest = new DigestStream('SHA-256');
  await body.body.pipeTo(digest);
  return hex(await digest.digest);
}

/**
 * Orders versions the way the app does for its own updates (semantic versioning: 1.0.0-rc.2 < 1.0.0-rc.10 < 1.0.0),
 * so a stale re-run cannot move the download links back to an older build.
 */
/** Two digit strings as numbers, exactly at any length (Number loses digits past 2^53): fewer digits is smaller. */
function compareDigits(p, q) {
  const a = p.replace(/^0+(?=.)/, ''), b = q.replace(/^0+(?=.)/, '');
  if (a === b) return 0;
  if (a.length !== b.length) return a.length < b.length ? -1 : 1;
  return a < b ? -1 : 1;
}

export function compareVersions(a, b) {
  const split = (v) => {
    const [core, pre] = String(v).split(/-(.*)/s);
    return { core: core.split('.'), pre: pre ? pre.split('.') : [] };
  };
  const x = split(a), y = split(b);
  for (let i = 0; i < 3; i++) {
    const c = compareDigits(x.core[i] ?? '0', y.core[i] ?? '0');
    if (c) return c;
  }
  if (!x.pre.length || !y.pre.length) return x.pre.length === y.pre.length ? 0 : x.pre.length ? -1 : 1;
  for (let i = 0; i < Math.max(x.pre.length, y.pre.length); i++) {
    const p = x.pre[i], q = y.pre[i];
    if (p === undefined) return -1;
    if (q === undefined) return 1;
    if (p === q) continue;
    const pn = /^[0-9]+$/.test(p), qn = /^[0-9]+$/.test(q);
    if (pn && qn) {
      const c = compareDigits(p, q);
      if (!c) continue;
      return c;
    }
    if (pn !== qn) return pn ? -1 : 1;
    return p < q ? -1 : 1;
  }
  return 0;
}

async function serve(req, env, route, ctx) {
  const cache = req.method === 'GET' && edgeCacheable(route) ? globalThis.caches?.default : undefined;
  if (cache) {
    // The cache answers Range and If-None-Match itself from the whole file it holds.
    const hit = await cache.match(cacheKey(req, true));
    if (hit) return hit;
  }
  const response = await fromBucket(req, env, route);
  // Keep only whole files (a 206 cannot be stored); the next Range request for it is then answered from the cache.
  if (cache && response.status === 200 && ctx?.waitUntil) ctx.waitUntil(cache.put(cacheKey(req), response.clone()).catch(() => {}));
  return response;
}

/**
 * The cache key: the URL without its query, so a query string cannot split or bypass the entry. A lookup carries the
 * request's Range and validators, which the cache answers itself; what is stored carries no request headers at all.
 */
function cacheKey(req, forLookup = false) {
  const url = new URL(req.url);
  url.search = '';
  const headers = new Headers();
  if (forLookup) for (const h of ['range', 'if-none-match', 'if-modified-since']) if (req.headers.has(h)) headers.set(h, req.headers.get(h));
  return new Request(url.toString(), { method: 'GET', headers });
}

async function fromBucket(req, env, route) {
  const isFeed = route.file.endsWith('.json'); // the signed feed or the installer pointer: small, and they change
  const range = req.headers.get('range') ? req.headers : undefined;
  const object = req.method === 'HEAD' ? await env.RELEASES.head(route.key) : await env.RELEASES.get(route.key, range ? { range } : undefined);
  if (!object) return json({ error: 'none' }, 404);

  const headers = new Headers();
  headers.set('content-type', isFeed ? 'application/json' : 'application/octet-stream');
  headers.set('accept-ranges', 'bytes');
  headers.set('etag', object.httpEtag ?? '');
  if (route.channel === 'early') headers.set('cache-control', 'private, no-store');
  // A tool can be corrected at its pinned URL (publish_tool.sh), so browsers ask again each time.
  else if (route.isTool) headers.set('cache-control', 'public, no-cache');
  else headers.set('cache-control', isFeed ? 'public, max-age=300' : 'public, max-age=31536000, immutable');
  headers.set('content-length', String(object.size));
  // Downloads arrive under their own name (a browser ignores the page's download attribute across sites).
  if (!route.file.endsWith('.json')) headers.set('content-disposition', `attachment; filename="${route.file}"`);
  if (req.method === 'HEAD') return new Response(null, { headers });

  let status = 200;
  if (range && object.range && typeof object.range.offset === 'number') {
    const offset = object.range.offset;
    const length = object.range.length ?? object.size - offset;
    status = 206;
    headers.set('content-range', `bytes ${offset}-${offset + length - 1}/${object.size}`);
    headers.set('content-length', String(length));
  }
  return new Response(object.body, { status, headers });
}

/**
 * Reads stable/<platform>/installer.json and redirects to the installer it names. Only a pointer signed with the update
 * signing key counts, and the redirect goes to the file named in its signed payload, so a pointer left in the bucket
 * by anything else (an older Worker, a hand edit) never reaches the website's buttons. The redirect is cached for five
 * minutes, so a newly published build reaches the buttons within that time; the file itself never changes.
 */
async function redirectToInstaller(env, platform, source) {
  const signed = await readSignedPointer(env, platform);
  if (!signed) return json({ error: 'no public build yet' }, 404);
  // The file must still be the one that was signed: same size and SHA-256. If it was replaced some other way (an
  // older Worker without the published-once rule), the link stops rather than send people bytes nobody signed.
  const key = `stable/${platform}/${signed.file}`;
  const file = await env.RELEASES.head(key);
  if (!file || file.size !== signed.size || (await storedSha256(env, key, file)) !== signed.sha256)
    return json({ error: 'the published installer does not match its signature' }, 503);
  return new Response(null, {
    status: 302,
    headers: {
      location: `/stable/${platform}/${signed.file}${source ? `?from=${source}` : ''}`,
      'cache-control': 'public, max-age=300',
    },
  });
}

/** The live pointer's signed payload, checked like an upload's (signature, kind, platform, file name), or null. */
async function readSignedPointer(env, platform) {
  const object = await env.RELEASES.get(`stable/${platform}/${INSTALLER_POINTER}`);
  if (!object) return null;
  try {
    const stored = JSON.parse(await new Response(object.body).text());
    if (!(await signedByUpdateKey(env, stored?.payload, stored?.signature))) return null;
    const doc = JSON.parse(stored.payload);
    return validPointer(doc, platform) ? doc : null;
  } catch {
    return null;
  }
}

/** A pointer payload for this platform: an installer's own name, with exactly its version in it. */
function validPointer(doc, platform) {
  return Boolean(doc) && doc.schema === 1 && doc.kind === 'installer' && doc.platform === platform &&
    typeof doc.version === 'string' && typeof doc.file === 'string' &&
    INSTALLER_FILE[platform].test(doc.file) && doc.file === installerName(platform, doc.version) &&
    Number.isSafeInteger(doc.size) && doc.size > 0 && SHA256.test(doc.sha256 ?? '') &&
    Number.isSafeInteger(doc.signed_at) && doc.signed_at > 0;
}

/** The one file name an installer of this version may have, so the pointer's version is exactly the file's. */
function installerName(platform, version) {
  return platform === 'windows-x64' ? `Aestra-${version}-windows-x64-setup.exe` : `Aestra-${version}-linux-x64.AppImage`;
}

/** CI names the newest installer. Only on `stable`, only an installer's name, only once the file is here at that size. */
/** True when `signatureHex` is the update signing key's Ed25519 signature over `payload` (UPDATE_PUBLIC_KEY, hex). */
export async function signedByUpdateKey(env, payload, signatureHex) {
  const pub = String(env.UPDATE_PUBLIC_KEY ?? '').trim();
  if (!/^[0-9a-f]{64}$/.test(pub) || !/^[0-9a-f]{128}$/.test(signatureHex ?? '')) return false;
  const bytes = (h) => new Uint8Array(h.match(/../g).map((b) => parseInt(b, 16)));
  try {
    const key = await crypto.subtle.importKey('raw', bytes(pub), { name: 'Ed25519' }, false, ['verify']);
    return await crypto.subtle.verify({ name: 'Ed25519' }, key, bytes(signatureHex), new TextEncoder().encode(payload));
  } catch {
    return false;
  }
}

/**
 * CI names the newest installer. The body is signed like the update feed: { payload, signature }, where payload is
 * the pointer as JSON and signature is the update signing key's Ed25519 signature over it (publish_installer.sh). So
 * the upload key alone cannot choose what the website's buttons download: only a build signed in the release workflow
 * can. Only on `stable`, only an installer's own name, only once the file is here with that size and SHA-256.
 */
async function putInstallerPointer(req, env, route) {
  if (route.channel !== 'stable' || !INSTALLER_FILE[route.platform]) return json({ error: 'wrong place' }, 409);
  let envelope;
  let doc;
  try {
    envelope = JSON.parse(await req.text());
    doc = JSON.parse(envelope?.payload);
  } catch {
    return json({ error: 'json' }, 400);
  }
  if (!(await signedByUpdateKey(env, envelope.payload, envelope.signature))) return json({ error: 'signature' }, 403);
  // `kind` and `platform` are signed too, so neither a feed's signature nor another platform's pointer fits here.
  if (!validPointer(doc, route.platform)) return json({ error: 'shape' }, 400);
  // The installer must be here, at that size, with the SHA-256 R2 checked when it was stored.
  const file = await env.RELEASES.head(`stable/${route.platform}/${doc.file}`);
  if (!file || file.size !== doc.size) return json({ error: 'installer missing or size differs' }, 409);
  if ((await storedSha256(env, `stable/${route.platform}/${doc.file}`, file)) !== doc.sha256) return json({ error: 'installer sha256 differs' }, 409);
  // Never back to an older build by accident (a stale re-run or a replayed old pointer). Going back on purpose is
  // itself signed, and bound to the exact pointer it replaces: the payload names that pointer's version
  // (rollback_from) and signature (rollback_from_signature), and when it was signed (signed_at). Every publish signs a
  // fresh signed_at, so once the links move on, even back to the same version, the rollback no longer fits anything.
  const current = await env.RELEASES.get(route.key);
  let live = null;
  let liveSignature = '';
  try {
    const stored = current ? JSON.parse(await new Response(current.body).text()) : null;
    if (stored && (await signedByUpdateKey(env, stored.payload, stored.signature))) {
      live = JSON.parse(stored.payload);
      liveSignature = stored.signature;
    }
  } catch {
    live = null;
  }
  // A pointer that is there but cannot be verified (written by anything else) hides the release history the checks
  // below rely on, so nothing is written over it: someone with Cloudflare account access removes it first.
  if (current && !live)
    return json({ error: 'the live pointer is not signed; remove stable/<platform>/installer.json in R2 before publishing' }, 409);
  // The same pointer again (a retried upload) changes nothing. Any other must be signed later than the live one, so
  // no pointer, forward or rollback, can be sent a second time once the links have moved past it.
  if (live && envelope.signature === liveSignature) return json({ ok: true, unchanged: true });
  if (live && Number.isSafeInteger(live.signed_at) && doc.signed_at <= live.signed_at)
    return json({ error: 'this pointer was signed before the live one; sign a new one' }, 409);
  if (live && typeof live.version === 'string' && compareVersions(doc.version, live.version) < 0) {
    const age = Date.now() / 1000 - Number(doc.signed_at);
    const rollback = doc.rollback_from === live.version && doc.rollback_from_signature === liveSignature &&
      Number.isFinite(age) && age > -300 && age < ROLLBACK_WINDOW_S;
    if (!rollback)
      return json({ error: `the download links are on ${live.version}, newer than ${doc.version}; a rollback must be signed for it (AESTRA_ROLLBACK=1)` }, 409);
  }
  // Kept flat for readers (the website reads version and size), with the signed envelope so anyone can check it.
  const body = JSON.stringify({
    schema: 1, version: doc.version, file: doc.file, size: doc.size, sha256: doc.sha256,
    payload: envelope.payload, signature: envelope.signature,
  });
  // Written only over the pointer the check above read: if another publish changed it meanwhile, this one is
  // refused instead of overwriting it (two publishes cannot both pass the check against the same predecessor).
  const onlyIf = current ? { etagMatches: current.etag } : new Headers({ 'if-none-match': '*' });
  const written = await env.RELEASES.put(route.key, body, { onlyIf, httpMetadata: { contentType: 'application/json' } });
  if (!written) return json({ error: 'the download links changed while this was published; run it again' }, 409);
  return json({ ok: true });
}

export default {
  async fetch(req, env, ctx) {
    const pathname = new URL(req.url).pathname;
    const isOwner = Boolean(env.REPORTS_KEY) && sameBytes(bearer(req), env.REPORTS_KEY);
    const reports = await handleReports(req, env, ctx, isOwner);
    if (reports) return reports;
    const counts = await handleCounts(req, env, isOwner);
    if (counts) return counts;
    const tool = parseToolRoute(pathname);
    if (tool) {
      if (req.method === 'GET' || req.method === 'HEAD') return serve(req, env, tool, ctx);
      if (req.method === 'PUT') {
        if (!isUploader(req, env)) return json({ error: 'auth' }, 401);
        const length = Number(req.headers.get('content-length') ?? 0);
        if (!req.body || !(length > 0)) return json({ error: 'body' }, 400);
        if (length > MAX_UPLOAD_BYTES) return json({ error: 'too large' }, 413);
        await env.RELEASES.put(tool.key, req.body, { httpMetadata: { contentType: 'application/octet-stream' } });
        return json({ ok: true });
      }
      return json({ error: 'method' }, 405);
    }
    const pack = parsePackRoute(pathname);
    if (pack) {
      if (req.method === 'GET' || req.method === 'HEAD') return serve(req, env, pack, ctx);
      if (req.method !== 'PUT') return json({ error: 'method' }, 405);
      if (!isUploader(req, env)) return json({ error: 'auth' }, 401);
      const length = Number(req.headers.get('content-length') ?? 0);
      if (!req.body || !(length > 0)) return json({ error: 'body' }, 400);
      if (length > MAX_UPLOAD_BYTES) return json({ error: 'too large' }, 413);
      return putOnce(req, env, pack.key, length);
    }
    const download = parseDownloadRoute(pathname);
    if (download) {
      if (req.method !== 'GET' && req.method !== 'HEAD') return json({ error: 'method' }, 405);
      return redirectToInstaller(env, download, sourceOf(new URL(req.url)));
    }
    const route = parseRoute(pathname);
    if (!route) return json({ error: 'none' }, 404);

    if (req.method === 'GET' || req.method === 'HEAD') {
      if (route.channel === 'early') {
        const hash = await founderHash(req, env);
        if (!hash) return json({ error: 'founders only' }, 401);
        const noted = noteSeen(env, hash, route);
        if (ctx?.waitUntil) ctx.waitUntil(noted);
        else await noted;
      }
      const response = await serve(req, env, route, ctx);
      if (response.ok || route.file === 'latest.json') count(env, ctx, countOf(req, route));
      return response;
    }

    if (req.method === 'PUT') {
      if (!isUploader(req, env)) return json({ error: 'auth' }, 401);
      const length = Number(req.headers.get('content-length') ?? 0);
      if (!req.body || !(length > 0)) return json({ error: 'body' }, 400);
      if (length > MAX_UPLOAD_BYTES) return json({ error: 'too large' }, 413);
      if (route.file === INSTALLER_POINTER) return putInstallerPointer(req, env, route);
      if (route.file === 'latest.json') {
        // The feed is small: check it is the envelope the app expects before it can replace the live one.
        const text = await req.text();
        let doc;
        try {
          doc = JSON.parse(text);
        } catch {
          return json({ error: 'json' }, 400);
        }
        if (typeof doc?.payload !== 'string' || !/^[0-9a-f]{128}$/.test(doc?.signature ?? '')) return json({ error: 'shape' }, 400);
        let payload;
        try {
          payload = JSON.parse(doc.payload);
        } catch {
          return json({ error: 'payload' }, 400);
        }
        if (payload.channel !== route.channel || payload.platform !== route.platform) return json({ error: 'wrong place' }, 409);
        // The package it names must already be here with the size it claims, so the feed never points at nothing.
        const name = decodeURIComponent(String(payload.url ?? '').split('/').pop() ?? '');
        const pkg = FILE.test(name) ? await env.RELEASES.head(`${route.channel}/${route.platform}/${name}`) : null;
        if (!pkg || pkg.size !== payload.size) return json({ error: 'package missing or size differs' }, 409);
        await env.RELEASES.put(route.key, text, { httpMetadata: { contentType: 'application/json' } });
        return json({ ok: true });
      }
      if (route.channel === 'stable') return putOnce(req, env, route.key, length);
      await env.RELEASES.put(route.key, req.body, { httpMetadata: { contentType: 'application/octet-stream' } });
      return json({ ok: true });
    }

    return json({ error: 'method' }, 405);
  },
};
