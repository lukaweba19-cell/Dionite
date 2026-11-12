// ============================================================================
// Dionite Server — moderation gate for authenticated writes
// ============================================================================
const { pool } = require('../database/models');

/// Reject banned accounts (and accounts that no longer exist) before handlers
/// touch any game data. Must run after authMiddleware.
async function requireActive(req, res, next) {
  try {
    const r = await pool.query('SELECT banned_at FROM users WHERE id=$1', [req.user.sub]);
    if (!r.rowCount) return res.status(401).json({ error: 'Account not found' });
    if (r.rows[0].banned_at) return res.status(403).json({ error: 'Account is banned' });
    next();
  } catch (e) { next(e); }
}

module.exports = { requireActive };
