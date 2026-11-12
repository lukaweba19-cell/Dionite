// ============================================================================
// Dionite Server — player market: list, browse, buy, cancel
//
// Gold lives in saves.blob; a sale moves it atomically and a 5% house fee
// (minimum 1) is recorded in market_transactions. Rejections never move gold.
// ============================================================================
const express = require('express');
const Joi = require('joi');
const { pool, withTransaction } = require('../database/models');
const { authMiddleware } = require('../auth/jwt');
const { requireActive } = require('../auth/active');
const { validateBody, rateLimit } = require('../middleware/validate');

const router = express.Router();

const FEE_PCT = 0.05;

const ListSchema = Joi.object({
  item: Joi.object().min(1).max(64).required(),
  price: Joi.number().integer().min(1).max(1e9).required(),
});

router.use(authMiddleware(true), requireActive,
  rateLimit({ points: process.env.MARKET_RATE_POINTS || 40, prefix: 'market' }));

router.get('/market/listings', async (req, res, next) => {
  try {
    const limit = Math.max(1, Math.min(100, parseInt(req.query.limit, 10) || 50));
    const r = await pool.query(
      `SELECT m.id, m.item, m.price, m.created_at, m.seller_id, u.name AS seller_name
       FROM market_listings m JOIN users u ON u.id = m.seller_id
       WHERE m.status='open'
       ORDER BY m.price ASC, m.created_at ASC
       LIMIT $1`, [limit]
    );
    res.json({ listings: r.rows });
  } catch (e) { next(e); }
});

router.get('/market/mine', async (req, res, next) => {
  try {
    const r = await pool.query(
      `SELECT id, item, price, status, buyer_id, created_at, closed_at
       FROM market_listings WHERE seller_id=$1 ORDER BY created_at DESC LIMIT 100`,
      [req.user.sub]
    );
    res.json({ listings: r.rows });
  } catch (e) { next(e); }
});

router.post('/market/listings', validateBody(ListSchema), async (req, res, next) => {
  try {
    const { item, price } = req.body;
    const ins = await pool.query(
      `INSERT INTO market_listings (seller_id, item, price)
       VALUES ($1,$2,$3) RETURNING id, created_at`,
      [req.user.sub, item, price]
    );
    res.json({ ok: true, id: ins.rows[0].id, price, fee: saleFee(price) });
  } catch (e) { next(e); }
});

router.post('/market/listings/:id/buy', async (req, res, next) => {
  try {
    const id = Number(req.params.id);
    if (!Number.isInteger(id) || id <= 0) return res.status(400).json({ error: 'Bad listing id' });
    const result = await withTransaction(async (tx) => {
      const l = await tx.query(
        'SELECT id, seller_id, price, status FROM market_listings WHERE id=$1 FOR UPDATE', [id]
      );
      if (!l.rowCount) return { status: 404, error: 'Listing not found' };
      const listing = l.rows[0];
      if (listing.status !== 'open') return { status: 409, error: 'Listing is no longer open' };
      if (Number(listing.seller_id) === Number(req.user.sub)) {
        return { status: 400, error: 'You cannot buy your own listing' };
      }
      const b = await tx.query('SELECT blob FROM saves WHERE user_id=$1 FOR UPDATE', [req.user.sub]);
      if (!b.rowCount) return { status: 404, error: 'Buyer has no save' };
      const price = Number(listing.price);
      if (goldOf(b.rows[0].blob) < price) return { status: 409, error: 'Not enough gold' };
      const s = await tx.query('SELECT blob FROM saves WHERE user_id=$1 FOR UPDATE', [listing.seller_id]);
      if (!s.rowCount) return { status: 409, error: 'Seller has no save' };

      const fee = saleFee(price);
      const net = price - fee;
      await tx.query(
        `UPDATE saves SET blob = jsonb_set(blob, '{gold}', to_jsonb($2::bigint)), updated_at=NOW()
         WHERE user_id=$1`, [req.user.sub, goldOf(b.rows[0].blob) - price]
      );
      await tx.query(
        `UPDATE saves SET blob = jsonb_set(blob, '{gold}', to_jsonb($2::bigint)), updated_at=NOW()
         WHERE user_id=$1`, [listing.seller_id, goldOf(s.rows[0].blob) + net]
      );
      await tx.query(
        `UPDATE market_listings SET status='sold', buyer_id=$2, closed_at=NOW() WHERE id=$1`,
        [id, req.user.sub]
      );
      await tx.query(
        `INSERT INTO market_transactions (listing_id, seller_id, buyer_id, price, fee)
         VALUES ($1,$2,$3,$4,$5)`,
        [id, listing.seller_id, req.user.sub, price, fee]
      );
      return { status: 200, body: { ok: true, price, fee, net } };
    });
    if (result.status !== 200) return res.status(result.status).json({ error: result.error });
    res.json(result.body);
  } catch (e) { next(e); }
});

router.post('/market/listings/:id/cancel', async (req, res, next) => {
  try {
    const id = Number(req.params.id);
    if (!Number.isInteger(id) || id <= 0) return res.status(400).json({ error: 'Bad listing id' });
    const l = await pool.query('SELECT seller_id, status FROM market_listings WHERE id=$1', [id]);
    if (!l.rowCount) return res.status(404).json({ error: 'Listing not found' });
    if (Number(l.rows[0].seller_id) !== Number(req.user.sub)) {
      return res.status(403).json({ error: 'Only the seller can cancel' });
    }
    if (l.rows[0].status !== 'open') return res.status(409).json({ error: 'Listing is not open' });
    await pool.query(
      `UPDATE market_listings SET status='cancelled', closed_at=NOW() WHERE id=$1`, [id]
    );
    res.json({ ok: true });
  } catch (e) { next(e); }
});

function goldOf(blob) {
  const value = Number((blob || {}).gold || 0);
  return Number.isFinite(value) && value > 0 ? Math.floor(value) : 0;
}

function saleFee(price) {
  return Math.max(1, Math.floor(price * FEE_PCT));
}

module.exports = router;
