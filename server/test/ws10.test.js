// ============================================================================
// WS10 API suite — records, market, duels, admin audit, hardening.
//
// Runs against PGlite (PostgreSQL compiled to WASM) so the real migrations and
// SQL run in-process without a system PostgreSQL install. The same pool
// adapter the production code uses is swapped in via setPool().
// ============================================================================
process.env.JWT_SECRET = process.env.JWT_SECRET || 'ws10-test-secret';

const test = require('node:test');
const assert = require('node:assert/strict');
const http = require('node:http');
const express = require('express');
const { PGlite } = require('@electric-sql/pglite');

const { pool, setPool, initDb } = require('../src/database/models');
const jwt = require('../src/auth/jwt');
const { rateLimit } = require('../src/middleware/validate');

const recordRoutes = require('../src/records/routes');
const marketRoutes = require('../src/market/routes');
const duelRoutes = require('../src/duels/routes');
const adminRoutes = require('../src/admin/routes');

let db;
let server;
let baseUrl;
let alice;
let bob;
let carol;
let admin;
const tokens = {};

function token(user) {
  return jwt.signAccess({ id: user.id, email: user.email, role: user.role });
}

async function api(path, { method = 'GET', as = null, body = null } = {}) {
  const headers = { 'content-type': 'application/json' };
  if (as) headers.authorization = `Bearer ${tokens[as]}`;
  const res = await fetch(baseUrl + path, {
    method,
    headers,
    body: body === undefined || body === null ? undefined : JSON.stringify(body),
  });
  let json = null;
  try { json = await res.json(); } catch (_) { /* empty body */ }
  return { status: res.status, body: json };
}

async function goldOf(userId) {
  const r = await db.query('SELECT blob FROM saves WHERE user_id=$1', [userId]);
  return Number(r.rows[0].blob.gold);
}

test.before(async () => {
  db = new PGlite();
  const adapter = {
    query: (text, params) => db.query(text, params),
    exec: (sql) => db.exec(sql),
    connect: async () => ({ query: (t, p) => db.query(t, p), release() {} }),
    end: () => db.close(),
  };
  setPool(adapter);
  await initDb(pool);

  const mk = async (email, role, gold) => {
    const u = (await db.query(
      'INSERT INTO users (email, name, role) VALUES ($1,$2,$3) RETURNING id, email, role',
      [email, email.split('@')[0], role]
    )).rows[0];
    await db.query('INSERT INTO saves (user_id, blob) VALUES ($1,$2)',
      [u.id, { level: 1, gold, spire_best_floor: 0 }]);
    return u;
  };
  alice = await mk('alice@test.dev', 'player', 1000);
  bob = await mk('bob@test.dev', 'player', 50);
  carol = await mk('carol@test.dev', 'player', 500);
  admin = await mk('admin@test.dev', 'admin', 0);
  for (const [name, u] of Object.entries({ alice, bob, carol, admin })) {
    tokens[name] = token(u);
  }

  const app = express();
  app.use(express.json());
  app.use('/api', recordRoutes);
  app.use('/api', marketRoutes);
  app.use('/api', duelRoutes);
  app.use('/api/admin', adminRoutes);
  app.use((err, req, res, next) => { // eslint-disable-line no-unused-vars
    res.status(err.status || 500).json({ error: err.message });
  });
  server = http.createServer(app);
  await new Promise((resolve) => server.listen(0, '127.0.0.1', resolve));
  baseUrl = `http://127.0.0.1:${server.address().port}`;
});

test.after(async () => {
  if (server) await new Promise((resolve) => server.close(resolve));
  if (db) await db.close();
});

test('records: authentication, validation and named rejections', async () => {
  assert.equal((await api('/api/records', { method: 'POST', body: {} })).status, 401);

  const badBoard = await api('/api/records', { method: 'POST', as: 'alice', body: { board: 'hacked', score: 1 } });
  assert.equal(badBoard.status, 400);
  const negative = await api('/api/records', { method: 'POST', as: 'alice', body: { board: 'spire', score: -5 } });
  assert.equal(negative.status, 400);
  const unknown = await api('/api/records', { method: 'POST', as: 'alice', body: { board: 'spire', score: 5, extra: true } });
  assert.equal(unknown.status, 200, 'unknown keys are stripped, not fatal');

  const before = await db.query("SELECT COUNT(*)::int AS c FROM records WHERE board='spire'");
  const rejected = await api('/api/records', { method: 'POST', as: 'alice', body: { board: 'spire', score: -1 } });
  assert.equal(rejected.status, 400);
  const after = await db.query("SELECT COUNT(*)::int AS c FROM records WHERE board='spire'");
  assert.equal(after.rows[0].c, before.rows[0].c, 'rejected submissions write nothing');
});

test('records: leaderboard keeps each player best and orders by score', async () => {
  await api('/api/records', { method: 'POST', as: 'alice', body: { board: 'spire', score: 100, floor: 3 } });
  await api('/api/records', { method: 'POST', as: 'alice', body: { board: 'spire', score: 250, floor: 5 } });
  await api('/api/records', { method: 'POST', as: 'bob', body: { board: 'spire', score: 400, floor: 6 } });
  await api('/api/records', { method: 'POST', as: 'carol', body: { board: 'campaign', score: 999 } });

  const board = await api('/api/records/leaderboard?board=spire&limit=10');
  assert.equal(board.status, 200);
  assert.equal(board.body.board, 'spire');
  assert.deepEqual(board.body.entries.map((e) => Number(e.user_id)), [Number(bob.id), Number(alice.id)]);
  assert.equal(Number(board.body.entries[1].score), 250, 'best run per player');
  assert.equal(board.body.entries.length, 2);

  const clamped = await api('/api/records/leaderboard?board=spire&limit=9999');
  assert.equal(clamped.status, 200);
  const wrongBoard = await api('/api/records/leaderboard?board=nope');
  assert.equal(wrongBoard.body.board, 'spire', 'unknown boards fall back to spire');

  const mine = await api('/api/records/me', { as: 'alice' });
  assert.equal(mine.status, 200);
  const spire = mine.body.boards.find((b) => b.board === 'spire');
  assert.equal(Number(spire.best), 250);
  assert.equal(spire.submissions, 3, 'all accepted submissions are counted');
});

test('market: listing validation, purchase moves gold exactly once', async () => {
  const free = await api('/api/market/listings', { method: 'POST', as: 'alice', body: { item: { id: 'sword' }, price: 0 } });
  assert.equal(free.status, 400);
  const noItem = await api('/api/market/listings', { method: 'POST', as: 'alice', body: { price: 10 } });
  assert.equal(noItem.status, 400);

  const listed = await api('/api/market/listings', { method: 'POST', as: 'alice', body: { item: { id: 'sword', rarity: 4 }, price: 200 } });
  assert.equal(listed.status, 200);
  const id = listed.body.id;

  const own = await api(`/api/market/listings/${id}/buy`, { method: 'POST', as: 'alice' });
  assert.equal(own.status, 400, 'cannot buy your own listing');

  const aliceBefore = await goldOf(alice.id);
  const bobBefore = await goldOf(bob.id);
  assert.equal(bobBefore, 50);
  const poor = await api(`/api/market/listings/${id}/buy`, { method: 'POST', as: 'bob' });
  assert.equal(poor.status, 409);
  assert.equal(poor.body.error, 'Not enough gold');
  assert.equal(await goldOf(alice.id), aliceBefore);
  assert.equal(await goldOf(bob.id), bobBefore);

  // Carol can afford it: 200 gold, 5% house fee (10), seller nets 190.
  const bought = await api(`/api/market/listings/${id}/buy`, { method: 'POST', as: 'carol' });
  assert.equal(bought.status, 200);
  assert.deepEqual(bought.body, { ok: true, price: 200, fee: 10, net: 190 });
  assert.equal(await goldOf(carol.id), 300);
  assert.equal(await goldOf(alice.id), aliceBefore + 190);

  const tx = await db.query('SELECT * FROM market_transactions WHERE listing_id=$1', [id]);
  assert.equal(tx.rowCount, 1);
  assert.equal(Number(tx.rows[0].fee), 10);

  const again = await api(`/api/market/listings/${id}/buy`, { method: 'POST', as: 'bob' });
  assert.equal(again.status, 409, 'a sold listing cannot be bought again');
  assert.equal(await goldOf(carol.id), 300, 'a rejected purchase spends nothing');
});

test('market: cancel is seller-only and closed listings leave the board', async () => {
  const listed = await api('/api/market/listings', { method: 'POST', as: 'bob', body: { item: { id: 'ring' }, price: 30 } });
  const id = listed.body.id;

  const intruder = await api(`/api/market/listings/${id}/cancel`, { method: 'POST', as: 'carol' });
  assert.equal(intruder.status, 403);

  const board = await api('/api/market/listings', { as: 'carol' });
  assert.ok(board.body.listings.some((l) => Number(l.id) === Number(id)));

  const cancelled = await api(`/api/market/listings/${id}/cancel`, { method: 'POST', as: 'bob' });
  assert.equal(cancelled.status, 200);
  const after = await api('/api/market/listings', { as: 'carol' });
  assert.ok(!after.body.listings.some((l) => Number(l.id) === Number(id)));

  const buyCancelled = await api(`/api/market/listings/${id}/buy`, { method: 'POST', as: 'carol' });
  assert.equal(buyCancelled.status, 409);

  const mine = await api('/api/market/mine', { as: 'bob' });
  const row = mine.body.listings.find((l) => Number(l.id) === Number(id));
  assert.equal(row.status, 'cancelled');
  const again = await api(`/api/market/listings/${id}/cancel`, { method: 'POST', as: 'bob' });
  assert.equal(again.status, 409);
});

test('duels: challenge gates, resolution and ELO update exactly once', async () => {
  const self = await api('/api/duels', { method: 'POST', as: 'alice', body: { opponent_id: Number(alice.id) } });
  assert.equal(self.status, 400);
  const ghost = await api('/api/duels', { method: 'POST', as: 'alice', body: { opponent_id: 99999 } });
  assert.equal(ghost.status, 404);
  const badId = await api('/api/duels', { method: 'POST', as: 'alice', body: { opponent_id: 'x' } });
  assert.equal(badId.status, 400);

  const challenge = await api('/api/duels', { method: 'POST', as: 'alice', body: { opponent_id: Number(bob.id) } });
  assert.equal(challenge.status, 200);
  const duelId = challenge.body.duel.id;
  assert.equal(challenge.body.duel.status, 'pending');
  assert.equal(Number(challenge.body.duel.challenger_rating), 1000);

  const duplicate = await api('/api/duels', { method: 'POST', as: 'bob', body: { opponent_id: Number(alice.id) } });
  assert.equal(duplicate.status, 409, 'a pending pair cannot be challenged twice');

  const outsider = await api(`/api/duels/${duelId}/resolve`, { method: 'POST', as: 'carol', body: { winner_id: Number(alice.id) } });
  assert.equal(outsider.status, 403);

  const badWinner = await api(`/api/duels/${duelId}/resolve`, { method: 'POST', as: 'alice', body: { winner_id: Number(alice.id) } });
  assert.equal(badWinner.status, 200);
  assert.equal(badWinner.body.delta, 16);
  assert.equal(badWinner.body.winner_rating, 1016);
  assert.equal(badWinner.body.loser_rating, 984);

  const again = await api(`/api/duels/${duelId}/resolve`, { method: 'POST', as: 'bob', body: { winner_id: Number(bob.id) } });
  assert.equal(again.status, 409, 'a resolved duel cannot be re-resolved');

  const rating = await api('/api/duels/rating', { as: 'bob' });
  assert.equal(rating.body.rating, 984);
  assert.equal(rating.body.losses, 1);

  const history = await api('/api/duels/history', { as: 'alice' });
  const row = history.body.duels.find((d) => Number(d.id) === Number(duelId));
  assert.equal(row.status, 'resolved');
  assert.equal(Number(row.winner_id), Number(alice.id));
});

test('duels: decline closes a pending duel without touching ratings', async () => {
  const challenge = await api('/api/duels', { method: 'POST', as: 'bob', body: { opponent_id: Number(carol.id) } });
  const id = challenge.body.duel.id;
  const ratingBefore = (await api('/api/duels/rating', { as: 'carol' })).body.rating;

  const declined = await api(`/api/duels/${id}/decline`, { method: 'POST', as: 'carol' });
  assert.equal(declined.status, 200);
  assert.equal((await api('/api/duels/rating', { as: 'carol' })).body.rating, ratingBefore);

  const resolveDeclined = await api(`/api/duels/${id}/resolve`, { method: 'POST', as: 'carol', body: { winner_id: Number(carol.id) } });
  assert.equal(resolveDeclined.status, 409);
  const twice = await api(`/api/duels/${id}/decline`, { method: 'POST', as: 'bob' });
  assert.equal(twice.status, 409);
});

test('admin: audit trail, bans gate writes and rejections spend nothing', async () => {
  const denied = await api('/api/admin/stats', { as: 'alice' });
  assert.equal(denied.status, 403);

  const stats = await api('/api/admin/stats', { as: 'admin' });
  assert.equal(stats.status, 200);
  assert.ok(stats.body.users >= 4);
  assert.ok(typeof stats.body.open_listings === 'number');

  const before = await goldOf(bob.id);
  const zero = await api(`/api/admin/players/${bob.id}/grant_gold`, { method: 'POST', as: 'admin', body: { amount: 0 } });
  assert.equal(zero.status, 400);
  const huge = await api(`/api/admin/players/${bob.id}/grant_gold`, { method: 'POST', as: 'admin', body: { amount: 1e12 } });
  assert.equal(huge.status, 400);
  assert.equal(await goldOf(bob.id), before, 'rejected grants move no gold');

  const grant = await api(`/api/admin/players/${bob.id}/grant_gold`, { method: 'POST', as: 'admin', body: { amount: 25 } });
  assert.equal(grant.status, 200);
  assert.equal(grant.body.gold, before + 25);

  const audit = await api('/api/admin/audit', { as: 'admin' });
  assert.ok(audit.body.entries.some((e) => e.action === 'player.grant_gold' && Number(e.target_user_id) === Number(bob.id)));

  const ban = await api(`/api/admin/players/${bob.id}/ban`, { method: 'POST', as: 'admin' });
  assert.equal(ban.status, 200);
  const banAgain = await api(`/api/admin/players/${bob.id}/ban`, { method: 'POST', as: 'admin' });
  assert.equal(banAgain.status, 409);

  const bannedRecord = await api('/api/records', { method: 'POST', as: 'bob', body: { board: 'spire', score: 8000 } });
  assert.equal(bannedRecord.status, 403, 'banned accounts cannot submit records');
  const bannedList = await api('/api/market/listings', { method: 'POST', as: 'bob', body: { item: { id: 'x' }, price: 5 } });
  assert.equal(bannedList.status, 403);

  const unban = await api(`/api/admin/players/${bob.id}/unban`, { method: 'POST', as: 'admin' });
  assert.equal(unban.status, 200);
  const allowed = await api('/api/records', { method: 'POST', as: 'bob', body: { board: 'spire', score: 8000 } });
  assert.equal(allowed.status, 200);

  const selfBan = await api(`/api/admin/players/${admin.id}/ban`, { method: 'POST', as: 'admin' });
  assert.equal(selfBan.status, 400);

  const deleteMissing = await api('/api/admin/players/99999', { method: 'DELETE', as: 'admin' });
  assert.equal(deleteMissing.status, 404);
  const deleteCarol = await api(`/api/admin/players/${carol.id}`, { method: 'DELETE', as: 'admin' });
  assert.equal(deleteCarol.status, 200);
  const auditAfter = await api('/api/admin/audit?limit=100', { as: 'admin' });
  assert.ok(auditAfter.body.entries.some((e) => e.action === 'player.delete'));
  assert.ok(auditAfter.body.entries.some((e) => e.action === 'player.ban'));
});

test('hardening: the rate limiter rejects the burst without calling through', async () => {
  const middleware = rateLimit({ points: 1, duration: 60, prefix: 'ws10-unit' });
  const run = () => new Promise((resolve) => {
    const req = { user: { sub: 'limiter-user' }, ip: '127.0.0.1' };
    const res = {
      statusCode: 200,
      status(code) { this.statusCode = code; return this; },
      json() { resolve(this.statusCode); },
    };
    middleware(req, res, () => resolve(200));
  });
  assert.equal(await run(), 200);
  assert.equal(await run(), 429);
});

test('all migrations are idempotent (reboot over an existing database)', async () => {
  await initDb(pool);
  const t = await db.query("SELECT table_name FROM information_schema.tables WHERE table_schema='public'");
  const names = t.rows.map((r) => r.table_name);
  for (const name of ['records', 'market_listings', 'market_transactions', 'duels', 'duel_ratings', 'admin_audit']) {
    assert.ok(names.includes(name), `missing table ${name}`);
  }
});
