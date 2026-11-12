// ============================================================================
// Dionite Server — records: run submission + per-board leaderboards
// ============================================================================
const express = require('express');
const Joi = require('joi');
const { pool } = require('../database/models');
const { authMiddleware } = require('../auth/jwt');
const { requireActive } = require('../auth/active');
const { validateBody, rateLimit } = require('../middleware/validate');

const router = express.Router();

const BOARDS = ['spire', 'campaign', 'hardcore', 'duel'];

const SubmitSchema = Joi.object({
  board: Joi.string().valid(...BOARDS).required(),
  score: Joi.number().integer().min(0).max(1e12).required(),
  floor: Joi.number().integer().min(0).max(100000).default(0),
  meta: Joi.object().max(24).default({}),
});

router.post('/records', authMiddleware(true), requireActive,
  rateLimit({ points: process.env.RECORD_RATE_POINTS || 30, prefix: 'records' }),
  validateBody(SubmitSchema), async (req, res, next) => {
    try {
      const { board, score, floor, meta } = req.body;
      const ins = await pool.query(
        `INSERT INTO records (user_id, board, score, floor, meta)
         VALUES ($1,$2,$3,$4,$5) RETURNING id, created_at`,
        [req.user.sub, board, score, floor, meta]
      );
      res.json({ ok: true, id: ins.rows[0].id, created_at: ins.rows[0].created_at });
    } catch (e) { next(e); }
  });

router.get('/records/leaderboard', async (req, res, next) => {
  try {
    const board = BOARDS.includes(String(req.query.board)) ? String(req.query.board) : 'spire';
    const limit = Math.max(1, Math.min(100, parseInt(req.query.limit, 10) || 50));
    const r = await pool.query(
      `WITH best AS (
         SELECT DISTINCT ON (user_id) user_id, score, floor, meta, created_at
         FROM records WHERE board=$1
         ORDER BY user_id, score DESC, created_at ASC
       )
       SELECT b.user_id, u.name, b.score, b.floor, b.meta, b.created_at
       FROM best b JOIN users u ON u.id = b.user_id
       ORDER BY b.score DESC, b.created_at ASC
       LIMIT $2`,
      [board, limit]
    );
    res.json({ board, entries: r.rows });
  } catch (e) { next(e); }
});

router.get('/records/me', authMiddleware(true), async (req, res, next) => {
  try {
    const r = await pool.query(
      `SELECT board, MAX(score)::bigint AS best, COUNT(*)::int AS submissions
       FROM records WHERE user_id=$1 GROUP BY board ORDER BY board`,
      [req.user.sub]
    );
    res.json({ boards: r.rows });
  } catch (e) { next(e); }
});

module.exports = router;
