-- The D1 database `aestra-counts` (src/counts.mjs): totals only, nothing about anyone.
CREATE TABLE IF NOT EXISTS counts (
  day TEXT NOT NULL,
  kind TEXT NOT NULL,
  platform TEXT NOT NULL,
  version TEXT NOT NULL,
  source TEXT NOT NULL,
  n INTEGER NOT NULL,
  PRIMARY KEY (day, kind, platform, version, source)
);
