import { createClient } from 'redis';

// Redis is an optional speed-up. Every helper here treats a missing, slow or
// broken Redis as a cache miss, so it can never block or fail a payment.

const OPERATION_TIMEOUT_MS = 500;

const url = process.env.REDIS_URL;
const client = url
  ? createClient({
      url,
      disableOfflineQueue: true, // fail fast instead of queueing while disconnected
      socket: { reconnectStrategy: (retries) => Math.min(retries * 200, 5000) },
    })
  : null;

if (client) {
  let errorLogged = false; // log once per outage, not on every retry
  client.on('ready', () => {
    errorLogged = false;
    console.log('Redis connected.');
  });
  client.on('error', (err: Error) => {
    if (errorLogged) return;
    errorLogged = true;
    console.error('Redis unavailable, continuing without cache:', err.message || err);
  });
  client.connect().catch(() => undefined); // reported by the error handler
} else {
  console.log('REDIS_URL not set, running without cache.');
}

const attempt = async <T>(operation: Promise<T>): Promise<T | null> => {
  let timer: NodeJS.Timeout | undefined;
  const timeout = new Promise<null>((resolve) => {
    timer = setTimeout(() => resolve(null), OPERATION_TIMEOUT_MS);
  });
  try {
    return await Promise.race([operation, timeout]);
  } catch {
    return null;
  } finally {
    clearTimeout(timer);
  }
};

export const cacheGet = async (key: string): Promise<string | null> =>
  client?.isReady ? attempt(client.get(key)) : null;

export const cacheSet = async (key: string, value: string, ttlSeconds: number): Promise<void> => {
  if (client?.isReady) await attempt(client.set(key, value, { EX: ttlSeconds }));
};

export const cacheDelete = async (key: string): Promise<void> => {
  if (client?.isReady) await attempt(client.del(key));
};
