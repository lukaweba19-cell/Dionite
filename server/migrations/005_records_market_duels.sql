-- 005_records_market_duels.sql — WS10: records, player market, duels, admin audit.
-- Idempotent: the server boot path executes every migration in order.

-- Account moderation state (hardening). NULL = active.
ALTER TABLE users ADD COLUMN IF NOT EXISTS banned_at TIMESTAMPTZ;

-- ---------------------------------------------------------------- records --
-- One row per submitted run. Boards are fixed so clients cannot invent keys.
CREATE TABLE IF NOT EXISTS records (
    id          BIGSERIAL PRIMARY KEY,
    user_id     BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    board       TEXT NOT NULL CHECK (board IN ('spire', 'campaign', 'hardcore', 'duel')),
    score       BIGINT NOT NULL CHECK (score >= 0),
    floor       INTEGER NOT NULL DEFAULT 0 CHECK (floor >= 0),
    meta        JSONB NOT NULL DEFAULT '{}'::jsonb,
    created_at  TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
CREATE INDEX IF NOT EXISTS idx_records_board_score ON records(board, score DESC, created_at ASC);
CREATE INDEX IF NOT EXISTS idx_records_user ON records(user_id, board);

-- ----------------------------------------------------------------- market --
CREATE TABLE IF NOT EXISTS market_listings (
    id          BIGSERIAL PRIMARY KEY,
    seller_id   BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    item        JSONB NOT NULL,
    price       BIGINT NOT NULL CHECK (price > 0),
    status      TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'sold', 'cancelled')),
    buyer_id    BIGINT REFERENCES users(id) ON DELETE SET NULL,
    created_at  TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    closed_at   TIMESTAMPTZ
);
CREATE INDEX IF NOT EXISTS idx_market_open ON market_listings(status, price ASC, created_at ASC);
CREATE INDEX IF NOT EXISTS idx_market_seller ON market_listings(seller_id, created_at DESC);

-- Every completed sale, with the house fee recorded for auditing.
CREATE TABLE IF NOT EXISTS market_transactions (
    id          BIGSERIAL PRIMARY KEY,
    listing_id  BIGINT NOT NULL REFERENCES market_listings(id) ON DELETE CASCADE,
    seller_id   BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    buyer_id    BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    price       BIGINT NOT NULL CHECK (price > 0),
    fee         BIGINT NOT NULL DEFAULT 0 CHECK (fee >= 0),
    created_at  TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
CREATE INDEX IF NOT EXISTS idx_market_tx_user ON market_transactions(buyer_id, seller_id);

-- ------------------------------------------------------------------ duels --
CREATE TABLE IF NOT EXISTS duel_ratings (
    user_id     BIGINT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
    rating      INTEGER NOT NULL DEFAULT 1000 CHECK (rating >= 0),
    wins        INTEGER NOT NULL DEFAULT 0 CHECK (wins >= 0),
    losses      INTEGER NOT NULL DEFAULT 0 CHECK (losses >= 0),
    updated_at  TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

CREATE TABLE IF NOT EXISTS duels (
    id                BIGSERIAL PRIMARY KEY,
    challenger_id     BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    opponent_id       BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    status            TEXT NOT NULL DEFAULT 'pending'
                      CHECK (status IN ('pending', 'resolved', 'declined')),
    winner_id         BIGINT REFERENCES users(id) ON DELETE SET NULL,
    challenger_rating INTEGER NOT NULL DEFAULT 1000 CHECK (challenger_rating >= 0),
    opponent_rating   INTEGER NOT NULL DEFAULT 1000 CHECK (opponent_rating >= 0),
    rating_delta      INTEGER NOT NULL DEFAULT 0,
    created_at        TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    resolved_at       TIMESTAMPTZ,
    CHECK (challenger_id <> opponent_id)
);
CREATE INDEX IF NOT EXISTS idx_duels_challenger ON duels(challenger_id, created_at DESC);
CREATE INDEX IF NOT EXISTS idx_duels_opponent ON duels(opponent_id, created_at DESC);
CREATE UNIQUE INDEX IF NOT EXISTS idx_duels_pending_pair ON duels(
    LEAST(challenger_id, opponent_id), GREATEST(challenger_id, opponent_id)
) WHERE status = 'pending';

-- ------------------------------------------------------------ admin audit --
-- No FK on target_user_id: the audit row must survive a deleted account.
CREATE TABLE IF NOT EXISTS admin_audit (
    id             BIGSERIAL PRIMARY KEY,
    admin_id       BIGINT REFERENCES users(id) ON DELETE SET NULL,
    action         TEXT NOT NULL,
    target_user_id BIGINT,
    details        JSONB NOT NULL DEFAULT '{}'::jsonb,
    created_at     TIMESTAMPTZ NOT NULL DEFAULT NOW()
);
CREATE INDEX IF NOT EXISTS idx_admin_audit_recent ON admin_audit(created_at DESC);
