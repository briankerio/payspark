import { pool } from '@/db';

/** Field names match the public API, which the web client relies on. */
export interface MpesaPayment {
  _id: string;
  MerchantRequestID: string;
  CheckoutRequestID: string;
  ResultCode: number;
  ResultDesc: string;
  Amount: number;
  MpesaReceiptNumber: string;
  PhoneNumber: string;
  TransactionDate: Date;
}

/** Creates the payments table on first run. */
export const createPaymentsTable = async (): Promise<void> => {
  await pool.query(`
    CREATE TABLE IF NOT EXISTS payments (
      id                   BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
      merchant_request_id  TEXT,
      checkout_request_id  TEXT NOT NULL UNIQUE,
      result_code          INTEGER NOT NULL,
      result_desc          TEXT,
      amount               NUMERIC(12, 2) NOT NULL DEFAULT 0,
      mpesa_receipt_number TEXT NOT NULL,
      phone_number         TEXT NOT NULL,
      transaction_date     TIMESTAMPTZ NOT NULL DEFAULT now()
    );
    CREATE INDEX IF NOT EXISTS payments_transaction_date_idx
      ON payments (transaction_date DESC);
  `);
};

const COLUMNS = `
  id::text             AS "_id",
  merchant_request_id  AS "MerchantRequestID",
  checkout_request_id  AS "CheckoutRequestID",
  result_code          AS "ResultCode",
  result_desc          AS "ResultDesc",
  amount::float8       AS "Amount",
  mpesa_receipt_number AS "MpesaReceiptNumber",
  phone_number         AS "PhoneNumber",
  transaction_date     AS "TransactionDate"
`;

/** Saves a payment. Returns null if this checkout was already recorded. */
export const createPayment = async (
  payment: Omit<MpesaPayment, '_id' | 'TransactionDate'>
): Promise<MpesaPayment | null> => {
  const { rows } = await pool.query<MpesaPayment>(
    `INSERT INTO payments (
       merchant_request_id, checkout_request_id, result_code, result_desc,
       amount, mpesa_receipt_number, phone_number
     ) VALUES ($1, $2, $3, $4, $5, $6, $7)
     ON CONFLICT (checkout_request_id) DO NOTHING
     RETURNING ${COLUMNS}`,
    [
      payment.MerchantRequestID,
      payment.CheckoutRequestID,
      payment.ResultCode,
      payment.ResultDesc,
      payment.Amount,
      payment.MpesaReceiptNumber,
      payment.PhoneNumber,
    ]
  );
  return rows[0] ?? null;
};

export const findPaymentByCheckoutId = async (
  checkoutRequestId: string
): Promise<MpesaPayment | null> => {
  const { rows } = await pool.query<MpesaPayment>(
    `SELECT ${COLUMNS} FROM payments WHERE checkout_request_id = $1`,
    [checkoutRequestId]
  );
  return rows[0] ?? null;
};

export const listRecentPayments = async (limit = 50): Promise<MpesaPayment[]> => {
  const { rows } = await pool.query<MpesaPayment>(
    `SELECT ${COLUMNS} FROM payments ORDER BY transaction_date DESC, id DESC LIMIT $1`,
    [limit]
  );
  return rows;
};
