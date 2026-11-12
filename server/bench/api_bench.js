// ============================================================================
// Dionite — API benchmark.
//
// Boots the real routes against embedded PostgreSQL (PGlite), then measures
// mixed read/write latency over HTTP. Thresholds are generous so a shared
// runner does not flake: the point is to catch order-of-magnitude regressions
// (a missing index, an N+1 query, a route that stops using the pool).
// ============================================================================
process.env.JWT_SECRET = process.env.JWT_SECRET || 'bench-secret';
// The benchmark measures handler latency; rate limits are exercised by the API
// suite, so lift them here instead of tripping the limiter mid-run.
process.env.RECORD_RATE_POINTS = process.env.RECORD_RATE_POINTS || '100000';
process.env.MARKET_RATE_POINTS = process.env.MARKET_RATE_POINTS || '100000';
process.env.DUEL_RATE_POINTS = process.env.DUEL_RATE_POINTS || '100000';

const http = require('node:http');
const fs = require('node:fs');
const path = require('node:path');
const express = require('express');
const { PGlite } = require('@electric-sql/pglite');

const { pool, setPool, initDb } = require('../src/database/models');
const jwt = require('../src/auth/jwt');
const recordRoutes = require('../src/records/routes');
const marketRoutes = require('../src/market/routes');
const duelRoutes = require('../src/duels/routes');

const ITERATIONS = Number(process.env.BENCH_ITERATIONS || 120);
const P95_LIMIT_MS = Number(process.env.BENCH_P95_MS || 150);
const P50_LIMIT_MS = Number(process.env.BENCH_P50_MS || 60);

function percentile(sorted, p) {
  if (!sorted.length) return 0;
  const idx = Math.min(sorted.length - 1, Math.max(0, Math.ceil((p / 100) * sorted.length) - 1));
  return sorted[idx];
}

async function main() {
  const db = new PGlite();
  setPool({
    query: (text, params) => db.query(text, params),
    exec: (sql) => db.exec(sql),
    connect: async () => ({ query: (t, p) => db.query(t, p), release() {} }),
    end: () => db.close(),
  });
  await initDb(pool);

  const mk = async (email, gold) => {
    const u = (await db.query(
      'INSERT INTO users (email, name) VALUES ($1,$2) RETURNING id, email, role',
      [email, email.split('@')[0]]
    )).rows[0];
    await db.query('INSERT INTO saves (user_id, blob) VALUES ($1,$2)',
      [u.id, { level: 5, gold }]);
    return u;
  };
  const alice = await mk('bench-alice@test.dev', 100000);
  const bob = await mk('bench-bob@test.dev', 100000);
  const aliceToken = jwt.signAccess({ id: alice.id, email: alice.email, role: 'player' });
  const bobToken = jwt.signAccess({ id: bob.id, email: bob.email, role: 'player' });

  const app = express();
  app.use(express.json());
  app.use('/api', recordRoutes);
  app.use('/api', marketRoutes);
  app.use('/api', duelRoutes);
  app.use((err, req, res, next) => { // eslint-disable-line no-unused-vars
    res.status(err.status || 500).json({ error: err.message });
  });
  const server = http.createServer(app);
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  const base = `http://127.0.0.1:${server.address().port}`;

  const call = async (pathName, { method = 'GET', body, token } = {}) => {
    const res = await fetch(base + pathName, {
      method,
      headers: { 'content-type': 'application/json', ...(token ? { authorization: `Bearer ${token}` } : {}) },
      body: body === undefined ? undefined : JSON.stringify(body),
    });
    if (res.status >= 500) throw new Error(`${pathName} -> ${res.status}`);
    await res.text();
    return res.status;
  };

  // Warm-up: JIT, connection setup, first migration-backed query.
  for (let i = 0; i < 10; ++i) {
    await call('/api/records/leaderboard?board=spire');
    await call('/api/market/listings', { token: bobToken });
  }

  const timings = [];
  const perRoute = {};
  const routes = [
    ['leaderboard', () => call('/api/records/leaderboard?board=spire&limit=20')],
    ['record_submit', () => call('/api/records', {
      method: 'POST', token: aliceToken,
      body: { board: 'spire', score: 100 + Math.floor(Math.random() * 100000), floor: 4 },
    })],
    ['market_listings', () => call('/api/market/listings', { token: bobToken })],
  ];

  for (let i = 0; i < ITERATIONS; ++i) {
    const [name, fn] = routes[i % routes.length];
    const start = process.hrtime.bigint();
    const status = await fn();
    const ms = Number(process.hrtime.bigint() - start) / 1e6;
    if (status >= 400) throw new Error(`${name} returned ${status}`);
    timings.push(ms);
    (perRoute[name] = perRoute[name] || []).push(ms);
  }

  const sorted = [...timings].sort((a, b) => a - b);
  const p50 = percentile(sorted, 50);
  const p95 = percentile(sorted, 95);
  const max = sorted.length ? sorted[sorted.length - 1] : 0;
  const mean = timings.reduce((a, b) => a + b, 0) / Math.max(1, timings.length);

  const routeStats = {};
  for (const [name, values] of Object.entries(perRoute)) {
    const s = [...values].sort((a, b) => a - b);
    routeStats[name] = {
      count: values.length,
      p50: Number(percentile(s, 50).toFixed(2)),
      p95: Number(percentile(s, 95).toFixed(2)),
    };
  }

  const result = {
    iterations: timings.length,
    mean_ms: Number(mean.toFixed(2)),
    p50_ms: Number(p50.toFixed(2)),
    p95_ms: Number(p95.toFixed(2)),
    max_ms: Number(max.toFixed(2)),
    routes: routeStats,
    limits: { p50_ms: P50_LIMIT_MS, p95_ms: P95_LIMIT_MS },
  };

  const outDir = path.join(__dirname, '../../build/bench');
  fs.mkdirSync(outDir, { recursive: true });
  fs.writeFileSync(path.join(outDir, 'api.json'), JSON.stringify(result, null, 2) + '\n');

  console.log(JSON.stringify(result, null, 2));
  await new Promise((resolve) => server.close(resolve));
  await db.close();

  const ok = p50 <= P50_LIMIT_MS && p95 <= P95_LIMIT_MS;
  console.log(`API BENCH ${ok ? 'PASS' : 'FAIL'}: p50 ${result.p50_ms}ms (max ${P50_LIMIT_MS}), `
    + `p95 ${result.p95_ms}ms (max ${P95_LIMIT_MS}) over ${timings.length} requests`);
  if (!ok) process.exitCode = 1;
}

main().catch((e) => { console.error(e); process.exit(1); });
