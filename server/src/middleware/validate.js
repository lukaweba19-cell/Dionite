// ============================================================================
// Dionite Server — request hardening middleware
//
// Every write route validates its body against an explicit Joi schema (unknown
// keys rejected), and authenticated writes are rate limited per account.
// ============================================================================
const { RateLimiterMemory } = require('rate-limiter-flexible');

/// Validate `req.body` with a Joi schema, replacing it with the coerced value.
function validateBody(schema) {
  return (req, res, next) => {
    const { error, value } = schema.validate(req.body || {}, {
      abortEarly: true,
      stripUnknown: true,
      convert: true,
    });
    if (error) return res.status(400).json({ error: error.details[0].message });
    req.body = value;
    next();
  };
}

/// Per-user (falling back to IP) token bucket. Rejections spend nothing.
function rateLimit({ points, duration, prefix = 'rl' } = {}) {
  const limit = Number(points || process.env.RATE_LIMIT_POINTS || 60);
  const window = Number(duration || process.env.RATE_LIMIT_SECONDS || 60);
  const limiter = new RateLimiterMemory({ points: limit, duration: window });
  return async (req, res, next) => {
    const key = `${prefix}:${(req.user && req.user.sub) || req.ip}`;
    try {
      await limiter.consume(key, 1);
      next();
    } catch (_) {
      res.status(429).json({ error: 'Too many requests, slow down.' });
    }
  };
}

module.exports = { validateBody, rateLimit };
