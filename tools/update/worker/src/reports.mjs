// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
//
// Crash reports. Aestra asks after a crash; only a person who presses Send sends one.
//
//   PUT /reports/<id>          PUBLIC. One report as JSON, <id> made up by the app (32 hex), so sending the same one again
//                              after a lost answer stores it once. Nothing already here can be replaced or read this way.
//   GET /reports?day=<date>    the ids of a day      } Authorization: Bearer <REPORTS_KEY>: the owner only, not the
//   GET /reports/<day>/<id>    one report            } upload key, so CI cannot read them
//
// Reports are in their own private bucket, which deletes them after 90 days (a lifecycle rule, see README.md). The
// sender's address only feeds the limiter; it is not stored. Discord gets one line and the id, never the log or the dump.

const MAX_REPORT_BYTES = 4 * 1024 * 1024;
const MAX_REPORTS_PER_DAY = 500;
const ID = /^[0-9a-f]{32}$/;
const DAY = /^20[0-9]{2}-[0-9]{2}-[0-9]{2}$/;
const VERSION = /^[0-9]{1,4}\.[0-9]{1,4}\.[0-9]{1,4}(-[0-9A-Za-z.]{1,40})?$/;
const PLATFORMS = new Set(['windows-x64', 'linux-x64', 'macos-arm64']);
const TEXT = { system: 120, where: 200, plugin: 120, details: 8 * 1024, log: 256 * 1024, note: 4 * 1024, dump: 3 * 1024 * 1024 };

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), { status, headers: { 'content-type': 'application/json', 'cache-control': 'no-store' } });

/** The report with only the fields we know, or null. What a stranger sends is data: nothing else gets through. */
export function cleanReport(doc) {
  if (!doc || typeof doc !== 'object' || Array.isArray(doc)) return null;
  if (!VERSION.test(doc.version ?? '') || !PLATFORMS.has(doc.platform)) return null;
  const report = { version: doc.version, platform: doc.platform };
  for (const [name, max] of Object.entries(TEXT)) {
    const value = doc[name] ?? '';
    if (typeof value !== 'string' || value.length > max) return null;
    report[name] = value;
  }
  if (!/^[A-Za-z0-9+/]*={0,2}$/.test(report.dump)) return null;
  return report;
}

/** Text from a stranger on one Discord line: no line breaks, no formatting, no links, no mentions. */
const plain = (text, max) => text.replace(/[^\p{L}\p{N} .,+()_-]/gu, ' ').replace(/_/g, '\\_').replace(/\s+/g, ' ').trim().slice(0, max);

export function lineFor(report, day, id) {
  const where = plain(report.where, 80) || 'unknown place';
  const plugin = plain(report.plugin, 60);
  return `**${report.version}** closed on ${plain(report.system, 60) || report.platform}, in ${where}${plugin ? `, plugin ${plugin}` : ''}. Report ${day}/${id}`;
}

async function tellDiscord(env, line) {
  if (!env.REPORTS_WEBHOOK) return;
  try {
    // One counter for everybody: a flood of reports is not a flood of messages. The reports themselves are still kept.
    if (env.REPORT_LINES && !(await env.REPORT_LINES.limit({ key: 'all' })).success) return;
    await fetch(env.REPORTS_WEBHOOK, {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ content: line, allowed_mentions: { parse: [] } }),
    });
  } catch {
    // the report is stored; the line is a convenience
  }
}

async function receive(req, env, ctx, id, now) {
  const sender = req.headers.get('cf-connecting-ip') ?? 'unknown';
  if (env.REPORT_SENDERS && !(await env.REPORT_SENDERS.limit({ key: sender })).success) return json({ error: 'too many' }, 429);
  const length = Number(req.headers.get('content-length') ?? 0);
  if (!req.body || !(length > 0)) return json({ error: 'body' }, 400);
  if (length > MAX_REPORT_BYTES) return json({ error: 'too large' }, 413);
  let report = null;
  try {
    report = cleanReport(await req.json());
  } catch {
    // not JSON
  }
  if (!report) return json({ error: 'not a report' }, 400);

  const day = now.toISOString().slice(0, 10);
  const today = await env.REPORTS.list({ prefix: `${day}/`, limit: MAX_REPORTS_PER_DAY });
  if (today.objects.length >= MAX_REPORTS_PER_DAY) return json({ error: 'full for today' }, 503);
  const stored = await env.REPORTS.put(`${day}/${id}`, JSON.stringify(report), {
    onlyIf: new Headers({ 'if-none-match': '*' }),
    httpMetadata: { contentType: 'application/json' },
  });
  if (stored) {
    const told = tellDiscord(env, lineFor(report, day, id));
    if (ctx?.waitUntil) ctx.waitUntil(told);
    else await told;
  }
  return json({ ok: true });
}

/** Answers anything under /reports, or returns null for every other path. */
export async function handleReports(req, env, ctx, isOwner, now = new Date()) {
  const url = new URL(req.url);
  const parts = url.pathname.split('/').filter(Boolean);
  if (parts[0] !== 'reports') return null;
  if (!env.REPORTS) return json({ error: 'none' }, 404);
  if (req.method === 'PUT') return parts.length === 2 && ID.test(parts[1]) ? receive(req, env, ctx, parts[1], now) : json({ error: 'none' }, 404);
  if (req.method !== 'GET') return json({ error: 'method' }, 405);
  if (!isOwner) return json({ error: 'auth' }, 401);
  if (parts.length === 1) {
    const day = url.searchParams.get('day') ?? now.toISOString().slice(0, 10);
    if (!DAY.test(day)) return json({ error: 'day' }, 400);
    const found = await env.REPORTS.list({ prefix: `${day}/`, limit: MAX_REPORTS_PER_DAY });
    return json({ reports: found.objects.map((o) => o.key) });
  }
  if (parts.length !== 3 || !DAY.test(parts[1]) || !ID.test(parts[2])) return json({ error: 'none' }, 404);
  const object = await env.REPORTS.get(`${parts[1]}/${parts[2]}`);
  if (!object) return json({ error: 'none' }, 404);
  return new Response(object.body, { headers: { 'content-type': 'application/json', 'cache-control': 'private, no-store' } });
}
