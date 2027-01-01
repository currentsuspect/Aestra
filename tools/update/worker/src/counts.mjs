// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// How many, never who. Counts live in the D1 database `aestra-counts` as plain totals:
//
//   day · kind · platform · version · source · n
//
//   download  someone fetched the Windows setup or the AppImage. `source` is a word from SOURCES the link carried
//             (`?from=youtube`), or empty.
//   update    a copy of Aestra downloaded an update package.
//   week      a copy looked for updates for the first time this week (the app sends `x-aestra-week: first` and its
//             version, once a week, and only while "Count this copy" is on).
//
// There is no row per person or per request: a request adds one to a total and is gone. No IP address, no id, no country,
// no browser. The privacy page on aestra.studio says exactly this; change them together.
//
// Without the COUNTS binding nothing is counted. Counting is best effort: it never delays or fails a request.

export const SOURCES = new Set(['youtube', 'discord', 'instagram', 'tiktok', 'reddit', 'x', 'github', 'search', 'other']);
const VERSION = /^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}(-[0-9A-Za-z.]{1,40})?$/;
const INSTALLER = /^Aestra-(.+?)-(?:windows-x64-setup\.exe|linux-x64\.AppImage)$/;
const PACKAGE = /^Aestra-(.+?)-(?:windows-x64\.zip|linux-x64\.tar\.gz)$/;
const ROBOT = /bot\b|crawl|spider|preview|slurp|facebookexternalhit|headless/i;
const DAY = /^20\d\d-\d\d-\d\d$/;

/** The word a link carried, or '' for none. Anything we did not choose ourselves becomes 'other'. */
export function sourceOf(url) {
  const from = (url.searchParams.get('from') ?? '').toLowerCase();
  return !from ? '' : SOURCES.has(from) ? from : 'other';
}

/** The start of a file: a whole download, not the later pieces of one that was resumed. */
function fromTheStart(req) {
  const range = req.headers.get('range');
  return !range || range.trim() === 'bytes=0-';
}

/** What this request adds one to, or null. `route` is parseRoute's. */
export function countOf(req, route) {
  if (req.method !== 'GET') return null;
  if (route.file === 'latest.json') {
    if (req.headers.get('x-aestra-week') !== 'first') return null;
    const version = req.headers.get('x-aestra-version') ?? '';
    return { kind: 'week', platform: route.platform, version: VERSION.test(version) ? version : '', source: '' };
  }
  if (route.channel !== 'stable' || !fromTheStart(req)) return null;
  const installer = INSTALLER.exec(route.file)?.[1];
  const version = installer ?? PACKAGE.exec(route.file)?.[1];
  if (!version || !VERSION.test(version)) return null;
  if (installer) {
    // Link previews and browsers fetching ahead are not people downloading.
    if (ROBOT.test(req.headers.get('user-agent') ?? '') || /prefetch/i.test(req.headers.get('sec-purpose') ?? '')) return null;
    return { kind: 'download', platform: route.platform, version, source: sourceOf(new URL(req.url)) };
  }
  return { kind: 'update', platform: route.platform, version, source: '' };
}

/** Adds one, after the answer has gone out. */
export function count(env, ctx, what, now = new Date()) {
  if (!what || !env.COUNTS) return;
  const adding = (async () => {
    try {
      await env.COUNTS.prepare(
        'INSERT INTO counts (day, kind, platform, version, source, n) VALUES (?1, ?2, ?3, ?4, ?5, 1) ' +
        'ON CONFLICT (day, kind, platform, version, source) DO UPDATE SET n = n + 1',
      ).bind(now.toISOString().slice(0, 10), what.kind, what.platform, what.version, what.source).run();
    } catch {
      // best effort
    }
  })();
  ctx?.waitUntil?.(adding);
}

/** GET /counts?since=YYYY-MM-DD, for the owner (REPORTS_KEY). null when the request is for something else. */
export async function handleCounts(req, env, isOwner) {
  const url = new URL(req.url);
  if (url.pathname !== '/counts') return null;
  const answer = (body, status = 200) => Response.json(body, { status, headers: { 'cache-control': 'no-store' } });
  if (req.method !== 'GET') return answer({ error: 'method' }, 405);
  if (!isOwner) return answer({ error: 'auth' }, 401);
  if (!env.COUNTS) return answer({ error: 'counting is off' }, 503);
  const since = url.searchParams.get('since') ?? '';
  if (!DAY.test(since)) return answer({ error: 'since' }, 400);
  const { results } = await env.COUNTS.prepare(
    'SELECT day, kind, platform, version, source, n FROM counts WHERE day >= ?1 ORDER BY day, kind, platform, version, source',
  ).bind(since).all();
  return answer({ counts: results });
}
