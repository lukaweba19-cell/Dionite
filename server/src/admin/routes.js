// ============================================================================
// Dionite Server — admin routes (stats, players, gold, ban, audit)
//
// Every mutating action is validated, executed and written to admin_audit, so
// server-of-record changes are reconstructable. Banned accounts are refused by
// the authenticated write paths (auth/active.js).
// ============================================================================
const express = require('express');
const Joi = require('joi');
const { pool } = require('../database/models');
const { authMiddleware, adminMiddleware } = require('../auth/jwt');
const { validateBody } = require('../middleware/validate');

const router = express.Router();

const GrantSchema = Joi.object({
  amount: Joi.number().integer().min(-1e9).max(1e9).invalid(0).required(),
});

router.use(authMiddleware(true), adminMiddleware);

async function audit(adminId, action, targetUserId, details = {}) {
  await pool.query(
    `INSERT INTO admin_audit (admin_id, action, target_user_id, details)
     VALUES ($1,$2,$3,$4)`,
    [adminId, action, targetUserId, details]
  );
}

router.get('/stats', async (req, res, next) => {
  try {
    const [u, s, r, m, d] = await Promise.all([
      pool.query('SELECT COUNT(*)::int AS c FROM users'),
      pool.query('SELECT COUNT(*)::int AS c FROM saves'),
      pool.query('SELECT COUNT(*)::int AS c FROM spire_runs'),
      pool.query("SELECT COUNT(*)::int AS c FROM market_listings WHERE status='open'"),
      pool.query("SELECT COUNT(*)::int AS c FROM duels WHERE status='pending'"),
    ]);
    res.json({
      users: u.rows[0].c, saves: s.rows[0].c, spire_runs: r.rows[0].c,
      open_listings: m.rows[0].c, pending_duels: d.rows[0].c,
    });
  } catch (e) { next(e); }
});

router.get('/players', async (req, res, next) => {
  try {
    const r = await pool.query(`
      SELECT u.id, u.email, u.name, u.role, u.created_at, u.banned_at,
             COALESCE((s.blob->>'level')::int, 1)  AS level,
             COALESCE((s.blob->>'gold')::int, 0)   AS gold,
             COALESCE((s.blob->>'spire_best_floor')::int, 0) AS spire_best_floor
      FROM users u LEFT JOIN saves s ON s.user_id = u.id
      ORDER BY u.id ASC LIMIT 200`);
    res.json(r.rows);
  } catch (e) { next(e); }
});

router.delete('/players/:id', async (req, res, next) => {
  try {
    const target = Number(req.params.id);
    if (!Number.isInteger(target) || target <= 0) {
      return res.status(400).json({ error: 'Bad player id' });
    }
    if (target === Number(req.user.sub)) {
      return res.status(400).json({ error: 'Admins cannot delete their own account here' });
    }
    const u = await pool.query('SELECT email FROM users WHERE id=$1', [target]);
    if (!u.rowCount) return res.status(404).json({ error: 'Player not found' });
    await audit(req.user.sub, 'player.delete', target, { email: u.rows[0].email });
    await pool.query('DELETE FROM users WHERE id=$1', [target]);
    res.json({ ok: true });
  } catch (e) { next(e); }
});

router.post('/players/:id/grant_gold', validateBody(GrantSchema), async (req, res, next) => {
  try {
    const target = Number(req.params.id);
    if (!Number.isInteger(target) || target <= 0) {
      return res.status(400).json({ error: 'Bad player id' });
    }
    const amount = req.body.amount;
    const r = await pool.query(
      `UPDATE saves
       SET blob = jsonb_set(blob, '{gold}',
                            to_jsonb(GREATEST(0, COALESCE((blob->>'gold')::bigint, 0) + $2::bigint))),
           updated_at = NOW()
       WHERE user_id=$1
       RETURNING COALESCE((blob->>'gold')::bigint, 0) AS gold`,
      [target, amount]
    );
    if (!r.rowCount) return res.status(404).json({ error: 'Player has no save' });
    await audit(req.user.sub, 'player.grant_gold', target, { amount, gold: r.rows[0].gold });
    res.json({ ok: true, gold: r.rows[0].gold });
  } catch (e) { next(e); }
});

router.post('/players/:id/ban', async (req, res, next) => {
  try {
    const target = Number(req.params.id);
    if (!Number.isInteger(target) || target <= 0) {
      return res.status(400).json({ error: 'Bad player id' });
    }
    if (target === Number(req.user.sub)) {
      return res.status(400).json({ error: 'Admins cannot ban themselves' });
    }
    const r = await pool.query(
      'UPDATE users SET banned_at = NOW() WHERE id=$1 AND banned_at IS NULL RETURNING id', [target]
    );
    if (!r.rowCount) {
      const exists = await pool.query('SELECT banned_at FROM users WHERE id=$1', [target]);
      if (!exists.rowCount) return res.status(404).json({ error: 'Player not found' });
      return res.status(409).json({ error: 'Player is already banned' });
    }
    await audit(req.user.sub, 'player.ban', target, {});
    res.json({ ok: true });
  } catch (e) { next(e); }
});

router.post('/players/:id/unban', async (req, res, next) => {
  try {
    const target = Number(req.params.id);
    if (!Number.isInteger(target) || target <= 0) {
      return res.status(400).json({ error: 'Bad player id' });
    }
    const r = await pool.query(
      'UPDATE users SET banned_at = NULL WHERE id=$1 AND banned_at IS NOT NULL RETURNING id', [target]
    );
    if (!r.rowCount) {
      const exists = await pool.query('SELECT banned_at FROM users WHERE id=$1', [target]);
      if (!exists.rowCount) return res.status(404).json({ error: 'Player not found' });
      return res.status(409).json({ error: 'Player is not banned' });
    }
    await audit(req.user.sub, 'player.unban', target, {});
    res.json({ ok: true });
  } catch (e) { next(e); }
});

router.get('/audit', async (req, res, next) => {
  try {
    const limit = Math.max(1, Math.min(200, parseInt(req.query.limit, 10) || 50));
    const r = await pool.query(
      `SELECT a.id, a.action, a.target_user_id, a.details, a.created_at, a.admin_id, u.email AS admin_email
       FROM admin_audit a LEFT JOIN users u ON u.id = a.admin_id
       ORDER BY a.created_at DESC, a.id DESC LIMIT $1`, [limit]
    );
    res.json({ entries: r.rows });
  } catch (e) { next(e); }
});

module.exports = router;
