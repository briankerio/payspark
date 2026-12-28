import { Pool } from 'pg';

export const pool = new Pool({
  connectionString: process.env.DATABASE_URL,
  // Hosted databases can take several seconds to accept a new connection
  // (network distance, TLS, waking from sleep), so wait longer for one and
  // keep it open between payments.
  connectionTimeoutMillis: 30000,
  idleTimeoutMillis: 5 * 60 * 1000,
  keepAlive: true,
});

// Without this handler, a dropped idle connection would crash the server.
// The pool replaces the connection on the next query.
pool.on('error', (err: Error) => {
  console.error('PostgreSQL connection lost:', err.message);
});
