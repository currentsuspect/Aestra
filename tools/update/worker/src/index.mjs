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
//   GET|HEAD /download/<windows|linux>                PUBLIC. Redirects to the newest installer on `stable` (the website's
//                                                     download buttons point here, so a new build needs no site change)
//   PUT      /stable/<platform>/installer.json        CI names the newest installer (tools/update/publish_installer.sh); the
//                                                     file it names must already be here with the size it claims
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
  return !route.isTool && route.channel === 'stable' && !route.file.endsWith('.json');
}

/**
 * Stores a stable package or installer once. Uploading the same bytes again succeeds (so a publish job can be re-run
 * to finish a part-way release); different bytes under a name already published are refused, because Cloudflare's
 * edge may already be serving the first copy. A changed build needs a new version, hence a new file name.
 */
async function putOnce(req, env, key) {
  const incoming = new Uint8Array(await req.arrayBuffer());
  // Create-only, atomically in R2 (If-None-Match: *): of two uploads racing for a new name, exactly one is stored.
  const created = await env.RELEASES.put(key, incoming, {
    onlyIf: new Headers({ 'if-none-match': '*' }),
    httpMetadata: { contentType: 'application/octet-stream' },
  });
  if (created) return json({ ok: true });
  const existing = await env.RELEASES.get(key);
  const current = existing && existing.size === incoming.length ? new Uint8Array(await new Response(existing.body).arrayBuffer()) : null;
  let same = current !== null;
  for (let i = 0; same && i < incoming.length; i++) same = incoming[i] === current[i];
  if (same) return json({ ok: true, unchanged: true });
  return json({ error: 'already published with different bytes: a changed build needs a new version' }, 409);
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
 * Reads stable/<platform>/installer.json and redirects to the installer it names. The redirect is cached for five
 * minutes, so a newly published build reaches the website's buttons within that time; the file itself never changes.
 */
async function redirectToInstaller(env, platform) {
  const pointer = await env.RELEASES.get(`stable/${platform}/${INSTALLER_POINTER}`);
  let doc = null;
  try {
    doc = pointer ? JSON.parse(await new Response(pointer.body).text()) : null;
  } catch {
    doc = null;
  }
  if (!doc || !INSTALLER_FILE[platform].test(doc.file ?? '')) return json({ error: 'no public build yet' }, 404);
  return new Response(null, {
    status: 302,
    headers: {
      location: `/stable/${platform}/${doc.file}`,
      'cache-control': 'public, max-age=300',
    },
  });
}

/** The one file name an installer of this version may have, so the pointer's version is exactly the file's. */
function installerName(platform, version) {
  return platform === 'windows-x64' ? `Aestra-${version}-windows-x64-setup.exe` : `Aestra-${version}-linux-x64.AppImage`;
}

/** CI names the newest installer. Only on `stable`, only an installer's name, only once the file is here at that size. */
async function putInstallerPointer(req, env, route) {
  if (route.channel !== 'stable' || !INSTALLER_FILE[route.platform]) return json({ error: 'wrong place' }, 409);
  let doc;
  try {
    doc = JSON.parse(await req.text());
  } catch {
    return json({ error: 'json' }, 400);
  }
  const ok = doc && doc.schema === 1 && typeof doc.version === 'string' && typeof doc.file === 'string' &&
    INSTALLER_FILE[route.platform].test(doc.file) && doc.file === installerName(route.platform, doc.version) &&
    Number.isSafeInteger(doc.size) && doc.size > 0 && /^[0-9a-f]{64}$/.test(doc.sha256 ?? '');
  if (!ok) return json({ error: 'shape' }, 400);
  const file = await env.RELEASES.head(`stable/${route.platform}/${doc.file}`);
  if (!file || file.size !== doc.size) return json({ error: 'installer missing or size differs' }, 409);
  const body = JSON.stringify({ schema: 1, version: doc.version, file: doc.file, size: doc.size, sha256: doc.sha256 });
  await env.RELEASES.put(route.key, body, { httpMetadata: { contentType: 'application/json' } });
  return json({ ok: true });
}

export default {
  async fetch(req, env, ctx) {
    const pathname = new URL(req.url).pathname;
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
    const download = parseDownloadRoute(pathname);
    if (download) {
      if (req.method !== 'GET' && req.method !== 'HEAD') return json({ error: 'method' }, 405);
      return redirectToInstaller(env, download);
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
      return serve(req, env, route, ctx);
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
      if (route.channel === 'stable') return putOnce(req, env, route.key);
      await env.RELEASES.put(route.key, req.body, { httpMetadata: { contentType: 'application/octet-stream' } });
      return json({ ok: true });
    }

    return json({ error: 'method' }, 405);
  },
};
