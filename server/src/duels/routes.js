// ============================================================================
// Dionite Server — duels: challenge, resolve, decline, ratings
//
// Ratings are ELO (K=32) and updated exactly once per duel, in the same
// transaction that closes it. Only participants may resolve or decline.
// ============================================================================
const express = require('express');
const Joi = require('joi');
const { pool, withTransaction } = require('../database/models');
const { authMiddleware } = require('../auth/jwt');
const { requireActive } = require('../auth/active');
const { validateBody, rateLimit } = require('../middleware/validate');

const router = express.Router();
const K_FACTOR = 32;

const ChallengeSchema = Joi.object({
  opponent_id: Joi.number().integer().min(1).required(),
});

const ResolveSchema = Joi.object({
  winner_id: Joi.number().integer().min(1).required(),
});

router.use(authMiddleware(true), requireActive,
  rateLimit({ points: process.env.DUEL_RATE_POINTS || 40, prefix: 'duels' }));

router.get('/duels/history', async (req, res, next) => {
  try {
    const r = await pool.query(
      `SELECT d.*, cu.name AS challenger_name, ou.name AS opponent_name
       FROM duels d
       JOIN users cu ON cu.id = d.challenger_id
       JOIN users ou ON ou.id = d.opponent_id
       WHERE d.challenger_id=$1 OR d.opponent_id=$1
       ORDER BY d.created_at DESC LIMIT 50`,
      [req.user.sub]
    );
    res.json({ duels: r.rows });
  } catch (e) { next(e); }
});

router.get('/duels/rating', async (req, res, next) => {
  try {
    const r = await pool.query('SELECT * FROM duel_ratings WHERE user_id=$1', [req.user.sub]);
    res.json(r.rowCount ? r.rows[0] : { user_id: Number(req.user.sub), rating: 1000, wins: 0, losses: 0 });
  } catch (e) { next(e); }
});

router.post('/duels', validateBody(ChallengeSchema), async (req, res, next) => {
  try {
    const opponent = req.body.opponent_id;
    if (Number(opponent) === Number(req.user.sub)) {
      return res.status(400).json({ error: 'You cannot duel yourself' });
    }
    const o = await pool.query('SELECT id FROM users WHERE id=$1', [opponent]);
    if (!o.rowCount) return res.status(404).json({ error: 'Opponent not found' });
    const dup = await pool.query(
      `SELECT id FROM duels
       WHERE status='pending' AND LEAST(challenger_id, opponent_id)=LEAST($1::bigint,$2::bigint)
         AND GREATEST(challenger_id, opponent_id)=GREATEST($1::bigint,$2::bigint)`,
      [req.user.sub, opponent]
    );
    if (dup.rowCount) return res.status(409).json({ error: 'A duel with this player is already pending' });

    const out = await withTransaction(async (tx) => {
      await tx.query('INSERT INTO duel_ratings (user_id) VALUES ($1) ON CONFLICT (user_id) DO NOTHING', [req.user.sub]);
      await tx.query('INSERT INTO duel_ratings (user_id) VALUES ($1) ON CONFLICT (user_id) DO NOTHING', [opponent]);
      const mine = (await tx.query('SELECT rating FROM duel_ratings WHERE user_id=$1', [req.user.sub])).rows[0];
      const theirs = (await tx.query('SELECT rating FROM duel_ratings WHERE user_id=$1', [opponent])).rows[0];
      const ins = await tx.query(
        `INSERT INTO duels (challenger_id, opponent_id, challenger_rating, opponent_rating)
         VALUES ($1,$2,$3,$4) RETURNING id, status, challenger_rating, opponent_rating, created_at`,
        [req.user.sub, opponent, mine.rating, theirs.rating]
      );
      return ins.rows[0];
    });
    res.json({ ok: true, duel: out });
  } catch (e) { next(e); }
});

router.post('/duels/:id/resolve', validateBody(ResolveSchema), async (req, res, next) => {
  try {
    const id = Number(req.params.id);
    if (!Number.isInteger(id) || id <= 0) return res.status(400).json({ error: 'Bad duel id' });
    const winner = Number(req.body.winner_id);
    const result = await withTransaction(async (tx) => {
      const d = await tx.query('SELECT * FROM duels WHERE id=$1 FOR UPDATE', [id]);
      if (!d.rowCount) return { status: 404, error: 'Duel not found' };
      const duel = d.rows[0];
      if (duel.status !== 'pending') return { status: 409, error: 'Duel is already closed' };
      const me = Number(req.user.sub);
      const challenger = Number(duel.challenger_id);
      const opponent = Number(duel.opponent_id);
      if (me !== challenger && me !== opponent) return { status: 403, error: 'Not a participant' };
      if (winner !== challenger && winner !== opponent) {
        return { status: 400, error: 'Winner must be a participant' };
      }

      const loser = winner === challenger ? opponent : challenger;
      const expected = 1 / (1 + Math.pow(10, ((winner === challenger ? duel.opponent_rating : duel.challenger_rating) -
        (winner === challenger ? duel.challenger_rating : duel.opponent_rating)) / 400));
      const delta = Math.max(1, Math.round(K_FACTOR * (1 - expected)));

      const w = await tx.query(
        `UPDATE duel_ratings SET rating = rating + $2, wins = wins + 1, updated_at = NOW()
         WHERE user_id = $1 RETURNING rating`, [winner, delta]
      );
      const l = await tx.query(
        `UPDATE duel_ratings SET rating = GREATEST(0, rating - $2), losses = losses + 1, updated_at = NOW()
         WHERE user_id = $1 RETURNING rating`, [loser, delta]
      );
      await tx.query(
        `UPDATE duels SET status='resolved', winner_id=$2, rating_delta=$3, resolved_at=NOW()
         WHERE id=$1`, [id, winner, delta]
      );
      return {
        status: 200,
        body: { ok: true, winner_id: winner, delta, winner_rating: w.rows[0].rating, loser_rating: l.rows[0].rating },
      };
    });
    if (result.status !== 200) return res.status(result.status).json({ error: result.error });
    res.json(result.body);
  } catch (e) { next(e); }
});

router.post('/duels/:id/decline', async (req, res, next) => {
  try {
    const id = Number(req.params.id);
    if (!Number.isInteger(id) || id <= 0) return res.status(400).json({ error: 'Bad duel id' });
    const d = await pool.query('SELECT challenger_id, opponent_id, status FROM duels WHERE id=$1', [id]);
    if (!d.rowCount) return res.status(404).json({ error: 'Duel not found' });
    const duel = d.rows[0];
    const me = Number(req.user.sub);
    if (me !== Number(duel.challenger_id) && me !== Number(duel.opponent_id)) {
      return res.status(403).json({ error: 'Not a participant' });
    }
    if (duel.status !== 'pending') return res.status(409).json({ error: 'Duel is already closed' });
    await pool.query(`UPDATE duels SET status='declined', resolved_at=NOW() WHERE id=$1`, [id]);
    res.json({ ok: true });
  } catch (e) { next(e); }
});

module.exports = router;
