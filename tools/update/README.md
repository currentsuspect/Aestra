# Updates (update.aestra.studio)

The app asks `update.aestra.studio` whether a newer build exists for its channel and platform, and installs it from
Settings when you say so. The feed is signed; the app trusts the signature, not the host.

| Piece | Where |
| --- | --- |
| Feed format, signature check, version order | `AestraLicense/include/UpdateFeed.h` |
| Make a signed feed for a build | `tools/update/make_feed.py` |
| Publish a build (feed + package) | `tools/update/publish.sh` |
| Publish the installer people download from the website (setup.exe, AppImage) | `tools/update/publish_installer.sh` |
| Upload a helper program Aestra downloads on first use (FD-105: `deep-filter`), public at `/tools/<tool>/<version>/<file>`; the app pins its hash | `tools/update/publish_tool.sh` |
| Make and upload a content pack Aestra fetches when asked (the demo song), public at `/packs/<pack>/<version>/<file>`, published once; the app pins its hash | `tools/content/make_pack.py`, `tools/update/publish_pack.sh` |
| Post a test build in Discord's #test-builds (Beta Installer workflow, `publish: test`) | `tools/update/test_build.py` |
| Download size budget (FD-77): `publish.sh` refuses a package over its row | `tools/update/size_budget.txt`, `check_package_size.py` |
| The host (Cloudflare Worker + R2 bucket `aestra-releases`) | `tools/update/worker/` |
| Founder keys for the `early` channel | `tools/update/founders.py` |

## Channels
- `stable`: public. Supporters and everyone else.
- `early`: founders only. Every read needs `Authorization: Bearer <founder key>`; the Worker hashes it and looks it up in
  the `FOUNDERS` KV namespace (hashes only). `founders.py add "Name"` prints a key once; `revoke` cuts it off at once.
- Counting testers: each founder read notes, at most once a day, the day, the platform and the last package that key
  fetched (`seen:<key hash>` in the same namespace). No IP address and no machine id; the app sends nothing extra.
  `founders.py list` shows it. The tester READ ME says so in one line.

## Crash reports
- After a crash Aestra asks, every time; only Send sends. `PUT /reports/<id>` is public, takes one JSON report of at most
  4 MB, and keeps only the fields it knows (`worker/src/reports.mjs`). It never answers with a report's contents.
- Reports are in the private bucket `aestra-crash-reports`. Reading needs `REPORTS_KEY`, which is not the upload key.
- Nothing about the sender's address is stored; it only feeds the limiter (5 a minute). 500 reports a day at most.
- A private Discord channel gets one line for each: version, system, place, plugin, id. Never the log or the dump.
- Reading them: `reports.py list`, `reports.py show <day>/<id>`. It names the line of code when the build's symbols are at hand:
  `reports.py symbols <version>` fetches them from the Beta Installer run. GitHub keeps them 90 days, so do it once for every
  build that goes out.
- Set up once: `wrangler r2 bucket create aestra-crash-reports`, then
  `wrangler r2 bucket lifecycle add aestra-crash-reports delete-after-90-days --expire-days 90`, then the secrets named
  in `wrangler.toml`.

## Counts
- How many, never who: a total for each day, kind, platform, version and source (`worker/src/counts.mjs`). No row for a
  person or a request, no IP address, no id. Never kept anywhere else.
- `download`: the setup or the AppImage. A link can say where it was posted: `/download/windows?from=youtube`. Words the
  Worker does not know become `other`. The website adds the word itself.
- `week`: once a week Aestra adds two lines to its ordinary update check, `x-aestra-week: first` and its version. It tells
  the user once before the first time, and Settings > Updates > Count this copy turns it off.
- Reading them: `counts.py` (last four weeks). A copy that is offline, or has update checks off, is not in them.
- The privacy page on aestra.studio describes this. Change one, change the other, page first.
- To start counting, in this order: put the privacy page live; `wrangler d1 create aestra-counts`;
  `wrangler d1 execute aestra-counts --remote --file counts.sql`; fill in `[[d1_databases]]` in `wrangler.toml`; deploy.
  Without it the Worker counts nothing.

## Public downloads (the website's buttons)
- `update.aestra.studio/download/windows` and `/download/linux` redirect (cached 5 minutes) to the installer that
  `stable/<platform>/installer.json` names: `Aestra-<version>-windows-x64-setup.exe` or `Aestra-<version>-linux-x64.AppImage`.
  The website links there, so a new build needs no site change.
- `publish_installer.sh` uploads the installer first, then the pointer; the Worker refuses a pointer whose file is not
  there at that size, or that names anything but an installer for that platform. Only on `stable`.
- The Beta Installer workflow runs both scripts when started by hand with `publish: stable` (see `docs/technical/ci_workflows.md`).
- Stable packages and installers are kept in Cloudflare's cache in each data center that serves them (Workers Cache
  API), so after the first download in a city the rest come from there, not from the bucket in Western Europe. Feeds,
  pointers, tools and everything on `early` are never cached at the edge. Downloads arrive under their own file name
  (`Content-Disposition`).
- A stable package or installer is published once: the upload carries its SHA-256 (`x-aestra-sha256`), R2 checks the
  bytes against it as they stream in, and the name is created atomically. Uploading the same file again succeeds;
  different bytes under a name already there are refused (HTTP 409), since the edge may already serve the first copy.
  A changed build needs a new version. If a publish stops part-way, re-run it to finish. A file stored before R2 kept
  its SHA-256 is hashed as it streams from the bucket, so re-uploading the same bytes succeeds for it too. A write that
  fails for any other reason than a wrong SHA-256 gets HTTP 503 and the scripts retry it. If a name ever holds the
  wrong bytes (the upload key is the only way to write one), publish the right build under a new version, hence a new
  file name, and leave the wrong one unnamed by any pointer. Do not delete it and re-upload under the same name:
  Cloudflare's edge and browsers may still hold the wrong copy at that URL for up to a year.
- `/download/<platform>` also checks, on each redirect, that the named installer still has the size and SHA-256 that
  were signed. If it was replaced some other way (for example while an older Worker without the published-once rule
  was deployed), the link answers 503 instead of sending people unsigned bytes; publish a new version to recover.
- `installer.json` is signed with the update signing key, like the feed (`{payload, signature}`, payload carrying
  `kind: "installer"` and the platform). The Worker checks it with `UPDATE_PUBLIC_KEY` (wrangler.toml, the public half
  in `AestraLicense/update_public_key.hex`), so the upload key alone cannot change what the website's buttons give
  people; only a build signed in the release workflow can. `publish_installer.sh` needs `AESTRA_UPDATE_SIGNING_KEY`.
  The download links check the signature again when they redirect and go to the file named in the signed payload, so
  a pointer that got into the bucket any other way (an older Worker, a hand edit) is ignored: the link says "no public
  build yet" until a signed one is published.
- `installer.json` must name the stored file's SHA-256, and is refused when it would move the links to an older version
  than the live one (a stale re-run, or an old pointer sent again). To roll back on purpose:
  `AESTRA_ROLLBACK=1 publish_installer.sh ...`, which signs the live pointer it replaces (`rollback_from`, its version,
  and `rollback_from_signature`) into the payload; the Worker takes it only over that exact pointer and within an hour
  of `signed_at`. Every pointer carries its own `signed_at`, and the Worker takes a pointer only if it was signed later
  than the live one (sending the live pointer again is a no-op retry). So no saved pointer, forward or rollback, can be
  sent again once the links have moved past it: the upload key alone cannot roll back or replay one.
  `publish_installer.sh` reads the live pointer and signs a `signed_at` later than it. If the live pointer is not
  signed (left by anything else), the Worker refuses to write over it, since its history is lost: someone with
  Cloudflare account access removes it (`wrangler r2 object delete aestra-releases/stable/<platform>/installer.json
  --remote`) and then publishes. The Beta Installer workflow publishes the installers before the in-app feeds, so a
  stale re-run of an older build is refused before it can change the feeds. Each pointer is written only over the one
  its check read (R2 conditional put), so two publishes at once cannot leave the older one live; the loser gets 409.

## Operating the public downloads
- After a rollback, do not re-run the publish job of the build you rolled back from: a re-run signs a new pointer and
  counts as a fresh decision to publish that build again.
- Once this Worker is live, do not deploy an older one on the same bucket: the older Worker accepts any upload-key
  write to `installer.json`, including an old signed pointer, and this Worker cannot tell afterwards that it was
  superseded. Roll forward with a fix instead.
- If an `installer.json` needs the R2 delete above, the in-app feeds can still go out on their own with
  `publish.sh stable <platform> <version> <package> notes.txt`; the Beta Installer job publishes both only together.

## Keys (none are in the repo)
- **Signing key** (Ed25519): private half is the CI secret `AESTRA_UPDATE_SIGNING_KEY`, backed up in
  `~/.config/aestra-update/signing-seed.hex` (mode 600) on the owner's machine. The public half is built into the app.
  If it leaks: make a new pair, ship an app that trusts the new one, rotate the secret.
- **Upload key**: CI secret `AESTRA_UPDATE_UPLOAD_KEY`, also the Worker's `UPLOAD_KEY` secret. Only CI can write.

## Deploying the Worker
`cd tools/update/worker && npm test && wrangler deploy` with `CLOUDFLARE_EMAIL`, `CLOUDFLARE_API_KEY` and
`CLOUDFLARE_ACCOUNT_ID` set. The custom domain creates its own DNS record. Secrets: `wrangler secret put UPLOAD_KEY`.
