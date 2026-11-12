// ============================================================================
// Dionite Server — PostgreSQL pool, migration boot and transactions
// ============================================================================
const fs = require('fs');
const path = require('path');
const { Pool } = require('pg');

const MIGRATIONS_DIR = path.join(__dirname, '../../migrations');

let currentPool = new Pool({
  connectionString: process.env.DATABASE_URL || 'postgres://dionite:dionite@localhost:5432/dionite',
  max: 20,
  idleTimeoutMillis: 30000,
});

// Stable handle so routes/tests never hold a stale pool: every call resolves
// against whatever pool is current. Tests swap in an embedded Postgres.
const pool = {
  query: (text, params) => currentPool.query(text, params),
  exec: (sql) => (typeof currentPool.exec === 'function' ? currentPool.exec(sql) : currentPool.query(sql)),
  connect: () => (currentPool.connect
    ? currentPool.connect()
    : Promise.resolve({ query: (t, p) => currentPool.query(t, p), release() {} })),
  end: () => (currentPool.end ? currentPool.end() : Promise.resolve()),
};

function setPool(p) {
  currentPool = p;
}

function migrationFiles() {
  return fs.readdirSync(MIGRATIONS_DIR)
    .filter((f) => f.endsWith('.sql'))
    .sort();
}

// Apply every migration in order. They are written idempotently, so a reboot
// over an existing database is a no-op rather than an error.
async function initDb(p) {
  for (const file of migrationFiles()) {
    const sql = fs.readFileSync(path.join(MIGRATIONS_DIR, file), 'utf8');
    if (typeof p.exec === 'function') await p.exec(sql);
    else await p.query(sql);
  }
}

// Run `fn(client)` inside BEGIN/COMMIT, rolling back on any throw.
async function withTransaction(fn) {
  const client = await pool.connect();
  try {
    await client.query('BEGIN');
    const out = await fn(client);
    await client.query('COMMIT');
    return out;
  } catch (e) {
    try { await client.query('ROLLBACK'); } catch (_) { /* already aborted */ }
    throw e;
  } finally {
    client.release();
  }
}

module.exports = { pool, setPool, withTransaction, initDb, migrationFiles };
