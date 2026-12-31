# PaySpark

**Pay-to-enter access control with M-Pesa, an ESP32 and a servo-driven gate.**

PaySpark is an end-to-end IoT payment terminal. A customer types a phone number and amount on a physical keypad, approves the M-Pesa prompt on their phone, and the gate unlocks once the payment is confirmed. It suits pools, gyms, parking and events: anywhere entry depends on payment. A companion web client adds browser payments and transaction reports.

![ESP32](https://img.shields.io/badge/ESP32-Arduino_Core-E7352C?logo=espressif&logoColor=white)
![M-Pesa](https://img.shields.io/badge/M--Pesa-Daraja_STK_Push-43B02A)
![TypeScript](https://img.shields.io/badge/TypeScript-5.x-3178C6?logo=typescript&logoColor=white)
![Express](https://img.shields.io/badge/Express-5.x-000000?logo=express&logoColor=white)
![PostgreSQL](https://img.shields.io/badge/PostgreSQL-database-4169E1?logo=postgresql&logoColor=white)
![Redis](https://img.shields.io/badge/Redis-optional_cache-FF4438?logo=redis&logoColor=white)
![React](https://img.shields.io/badge/React-18-61DAFB?logo=react&logoColor=black)

> **Type. Approve. Enter.** No cash, no card reader, no app to install.

---

## Table of Contents

- [Highlights](#highlights)
- [Architecture](#architecture)
- [Repository Structure](#repository-structure)
- [Terminal Experience](#terminal-experience)
- [Hardware and Wiring](#hardware-and-wiring)
- [Quick Start](#quick-start)
- [Configuration](#configuration)
- [API Reference](#api-reference)
- [Deployment Notes](#deployment-notes)
- [Limitations](#limitations)
- [Roadmap](#roadmap)
- [Extending: Card Payments with Stripe](#extending-card-payments-with-stripe)
- [Acknowledgements](#acknowledgements)

---

## Highlights

| | |
|---|---|
| **Controller** | ESP32 DevKit (30 or 38-pin) |
| **Interface** | 4x3 matrix keypad and 16x2 I2C LCD |
| **Actuator** | SG90 servo: unlocks for 5 seconds, then re-locks |
| **Payments** | Safaricom Daraja STK Push, 1 to 150,000 KES |
| **Result tracking** | HTTP polling every 3 seconds on the terminal, Socket.IO in the browser |
| **Backend** | Node.js, Express, TypeScript, PostgreSQL and an optional Redis cache |
| **Web client** | React + Vite, with a live transaction list and Excel and PDF reports |
| **Safeguards** | Input validation, rate limiting, `helmet` headers and startup configuration checks |

---

## Architecture

```mermaid
flowchart LR
    subgraph T["Terminal"]
        K["4x3 Keypad"] --> E["ESP32"]
        E --> L["16x2 LCD"]
        E --> S["Servo gate"]
    end
    W["React web client"]
    B["Express backend"]
    D[("PostgreSQL")]
    R[("Redis cache")]
    M["Safaricom Daraja"]
    P["Customer's phone"]

    E <-->|"HTTP: pay and poll"| B
    W <-->|"HTTP and Socket.IO"| B
    B <--> D
    B <-.->|"Optional"| R
    B -->|"STK Push"| M
    M -->|"Callback"| B
    M <-->|"PIN prompt"| P
```

### Life of a Payment

```mermaid
sequenceDiagram
    actor C as Customer
    participant E as ESP32
    participant B as Backend
    participant M as Daraja
    participant D as PostgreSQL

    C->>E: Enter phone and amount
    E->>B: POST /api/stkpush
    B->>M: STK Push request
    M-->>B: CheckoutRequestID
    B-->>E: CheckoutRequestID
    M->>C: PIN prompt on phone
    loop Every 3 seconds, up to 90 seconds
        E->>B: GET /api/stkpush/status/:id
        B-->>E: pending
    end
    C->>M: Enter PIN
    M->>B: Payment callback
    B->>D: Save result
    E->>B: GET /api/stkpush/status/:id
    B-->>E: success
    E->>C: Gate unlocks for 5 seconds
```

**Why polling?** The terminal only makes short, independent HTTP requests. If one fails, the next poll tries again, with no persistent connection to restore.

---

## Repository Structure

```text
PaySpark/
├── esp32/
│   ├── esp32.cpp                # Firmware: keypad, LCD, servo and HTTP polling
│   └── secrets.example.h        # Wi-Fi credentials template
├── backend/
│   ├── src/
│   │   ├── index.ts             # Server entry point, middleware and Socket.IO
│   │   ├── cache.ts             # Optional Redis cache
│   │   ├── routes/mpesa.ts      # STK Push, callback, status and transactions
│   │   ├── db.ts                # PostgreSQL connection
│   │   └── models/Payments.ts   # Payment table and queries
│   └── .env.example             # Configuration template
├── client/
│   └── src/pages/
│       ├── homepage.tsx         # Landing page (/)
│       ├── lipanampesa.tsx      # Pay with M-Pesa (/pay/mpesa)
│       └── transaction.tsx      # History and exports (/transactions)
└── README.md
```

---

## Terminal Experience

| Step | LCD | What happens |
|---|---|---|
| **1. Phone** | `Enter Phone` | Type at least 10 digits, e.g. `0712345678`, then press `#` |
| **2. Amount** | `Amount:` | Type the amount in KES, then press `#` |
| **3. Approve** | `Check Phone & Pay` | The customer enters their M-Pesa PIN; the keypad is locked |
| **4. Enter** | `PAYMENT SUCCESS` | The gate unlocks, then re-locks after 5 seconds |

Press `*` while typing to clear everything and start again. After any result, the terminal returns to `Enter Phone`.

### Payment Results

| Status | LCD | Meaning |
|---|---|---|
| `success` | `PAYMENT SUCCESS` | Paid; the gate opens |
| `cancelled` | `USER CANCELLED` | The customer dismissed the prompt |
| `wrong_pin` | `WRONG PIN` | Incorrect M-Pesa PIN |
| `insufficient_funds` | `INSUFFICIENT FUNDS` | Balance too low |
| `timeout` | `MPESA TIMEOUT` | M-Pesa reported a timeout |
| `failure` | `PAYMENT FAILED` | Any other M-Pesa error |
| *(no result)* | `Still checking` | Nothing arrived within 90 seconds; see below |

After 90 seconds the keypad is freed, but the terminal keeps checking the payment in the background for about 10 minutes and opens the gate if it is confirmed. Unfinished payments are saved to flash, so they survive a restart.

---

## Hardware and Wiring

| ESP32 DevKit | Matrix keypad | 16x2 LCD | SG90 servo |
|:---:|:---:|:---:|:---:|
| <img src="https://commons.wikimedia.org/wiki/Special:FilePath/ESP32_Dev_Board.jpg?width=420" alt="ESP32 development board" width="200"> | <img src="https://commons.wikimedia.org/wiki/Special:FilePath/Keypad_arduino.jpg?width=420" alt="Matrix membrane keypad" width="200"> | <img src="https://commons.wikimedia.org/wiki/Special:FilePath/MELT_16x2_LCD_alphanumeric_display_07(DXO).jpg?width=420" alt="16x2 LCD display" width="200"> | <img src="https://commons.wikimedia.org/wiki/Special:FilePath/Tower_Pro_SG90_micro_servo_motor.jpg?width=420" alt="SG90 micro servo motor" width="200"> |

*Photos are for reference; the keypad shown is a 4x4, while this project uses a 4x3. See [Acknowledgements](#acknowledgements) for credits.*

| Component | Pin | ESP32 | Notes |
|---|---|---|---|
| **Keypad** | R1, R2, R3, R4 | GPIO 14, 27, 26, 25 | Rows, in order |
| | C1, C2, C3 | GPIO 33, 32, 13 | Columns, in order |
| **LCD** | SDA | GPIO 21 | I2C data |
| | SCL | GPIO 22 | I2C clock |
| | VCC | 5V | |
| | GND | GND | |
| **Servo** | Signal | GPIO 4 | PWM control |
| | VCC (red) | **External 5V** | Not the ESP32's 5V pin |
| | GND (brown/black) | GND | **Shared** with the external supply |

> [!WARNING]
> An SG90 can briefly draw 500-700 mA when starting or stalling, enough to brown out a USB-powered ESP32. Use a separate 5V supply and connect the grounds. Drive larger actuators, such as a solenoid lock, through a suitable relay or MOSFET with their own supply.

---

## Quick Start

### Prerequisites

- Node.js 20+ and npm
- A PostgreSQL server, local or hosted
- Optional: a Redis server
- A [Safaricom Daraja](https://developer.safaricom.co.ke/) app with STK Push credentials
- A public HTTPS URL for callbacks, such as an [ngrok](https://ngrok.com/) tunnel
- Arduino IDE or PlatformIO, plus the hardware above

### 1. Backend

```bash
git clone https://github.com/briankerio/PaySpark.git
cd PaySpark/backend
npm install
cp .env.example .env
```

Create the database. The server creates the `payments` table on first start:

```bash
createdb -U postgres payspark
```

Expose port 5000 so that Safaricom can deliver callbacks:

```bash
ngrok http 5000
```

Fill in `.env` (see [Configuration](#configuration)), setting `MPESA_CALLBACK_URL` to your public URL followed by `/api/stkpush/callback`. Then start the server:

```bash
npm run dev
```

If a required variable is missing, the server names it and exits.

### 2. ESP32 Firmware

1. Open [`esp32/esp32.cpp`](esp32/esp32.cpp) in PlatformIO, or rename it to `.ino` for the Arduino IDE.
2. Install these libraries:

   | Library | Author |
   |---|---|
   | **Keypad** | Mark Stanley, Alexander Brevig |
   | **LiquidCrystal_I2C** | Frank de Brabander |
   | **ArduinoJson** (v6.x) | Benoit Blanchon |
   | **ESP32Servo** | Kevin Harrington, John K. Bennett |

3. Copy `esp32/secrets.example.h` to `esp32/secrets.h` and enter your Wi-Fi details. Git ignores `secrets.h`.
4. Set the backend's local IP address in `esp32.cpp`:

   ```cpp
   const char* api_stkpush = "http://192.168.1.148:5000/api/stkpush";
   const char* api_status_base = "http://192.168.1.148:5000/api/stkpush/status/";
   ```

5. Compile and upload. The LCD shows `Enter Phone` when the terminal is ready.

> [!TIP]
> If the LCD lights up but shows no text, check its I2C address. The firmware uses `0x27`; some modules use `0x3F`.

### 3. Web Client (Optional)

From the repository root:

```bash
cd client
npm install
cp .env.example .env
npm run dev -- --port 5174
```

Open `http://localhost:5174`.

---

## Configuration

### Backend (`backend/.env`)

| Variable | Required | Example | Description |
|---|:---:|---|---|
| `DATABASE_URL` | Yes | `postgresql://postgres:<password>@localhost:5432/payspark` | PostgreSQL connection string; URL-encode special characters in the password |
| `MPESA_CONSUMER_KEY` | Yes | | Daraja consumer key |
| `MPESA_CONSUMER_SECRET` | Yes | | Daraja consumer secret |
| `MPESA_PASSKEY` | Yes | | STK Push passkey |
| `MPESA_SHORTCODE` | Yes | `174379` | Business short code |
| `MPESA_CALLBACK_URL` | Yes | `https://<your-domain>/api/stkpush/callback` | Public HTTPS callback URL |
| `MPESA_BASE_URL` | Yes | `https://sandbox.safaricom.co.ke` | Daraja environment |
| `TILL_NO` | Yes * | `174379` | Number that receives the payment |
| `MPESA_TRANSACTIONTYPE` | Yes * | `CustomerPayBillOnline` | Daraja transaction type |
| `REDIS_URL` | | `redis://localhost:6379` | Redis connection string; leave empty to run without a cache |
| `PORT` | | `5000` | Server port |
| `NODE_ENV` | | `development` | Callback bodies are logged unless this is `production` |
| `CLIENT_ORIGIN` | | `http://localhost:5174` | Allowed Socket.IO origin |

\* Needed for payments, but not checked at startup.

### Web Client (`client/.env`)

| Variable | Required | Description |
|---|:---:|---|
| `VITE_API_URL` | Yes | Backend URL, including `/api` |
| `VITE_SOCKET_URL` | | Socket.IO URL; defaults to `VITE_API_URL` without `/api` |

### Firmware (`esp32/esp32.cpp`)

| Constant | Default | Description |
|---|---|---|
| `SERVO_CLOSED_ANGLE` | `0` | Locked position, in degrees |
| `SERVO_OPEN_ANGLE` | `90` | Unlocked position, in degrees |
| `GATE_OPEN_DURATION_MS` | `5000` | How long the gate stays unlocked |
| `POLL_INTERVAL_MS` | `3000` | Time between status checks |
| `PAYMENT_TIMEOUT_MS` | `90000` | How long the customer waits before the keypad is freed |
| `LATE_CHECK_LIMIT_MS` | `600000` | How long to keep checking in the background |

---

## API Reference

| Method | Endpoint | Purpose |
|---|---|---|
| `POST` | [`/api/stkpush`](#post-apistkpush) | Start a payment |
| `GET` | [`/api/stkpush/status/:checkoutRequestId`](#get-apistkpushstatuscheckoutrequestid) | Check a payment |
| `POST` | `/api/stkpush/callback` | Receive results from Safaricom |
| `GET` | `/api/transactions` | List the 50 most recent transactions |

Starting a payment is limited to **10 requests per minute per IP**. Exceeding it returns `429`. Status checks and callbacks are not limited.

### `POST /api/stkpush`

| Field | Type | Description |
|---|---|---|
| `phone` | string | `07...`, `01...`, `254...` or `+254...` |
| `amount` | number | 1 to 150,000 KES |

```bash
curl -X POST http://localhost:5000/api/stkpush \
  -H "Content-Type: application/json" \
  -d '{"phone": "0712345678", "amount": 100}'
```

A successful request returns Daraja's response. Keep its `CheckoutRequestID` to check the payment.

| Status | Cause |
|---|---|
| `400` | Missing or invalid phone number, or invalid amount |
| `500` | Daraja rejected the request or could not be reached |

### `GET /api/stkpush/status/:checkoutRequestId`

```json
{
  "status": "success",
  "resultCode": 0,
  "resultDesc": "The service request is processed successfully."
}
```

Until the callback arrives, this returns `404` with `{ "status": "pending" }`. See [Payment Results](#payment-results) for the other values.

### Socket.IO

| Direction | Event | Payload |
|---|---|---|
| Client to server | `join_checkout` | `{ checkoutRequestId }`: follow one payment |
| Client to server | `join_transactions` | Optional acknowledgement callback: follow all payments |
| Server to client | `transaction_update` | Status, amount, receipt, phone and result details for the followed payment |
| Server to client | `transaction_created` | The saved transaction, in the same format as `GET /api/transactions` |

---

## Deployment Notes

- **Redis:** when `REDIS_URL` is set, the backend caches the Daraja access token until shortly before it expires, and final payment results for one hour. If Redis is unavailable, payments continue without it. The cached token is a live credential, so keep Redis private and password-protected.
- **Secrets:** never commit `.env` files, Daraja credentials or real Wi-Fi details. If a key leaks, rotate it in the Daraja portal.
- **Going live:** replace the sandbox URL, short code, passkey and credentials with production values.
- **Access control:** put authentication in front of the backend before exposing it publicly.
- **Network:** the firmware uses plain HTTP, so keep the terminal and backend on a trusted local network.

---

## Limitations

- **No API authentication.** Anyone who can reach the backend can list transactions or follow them live, including full phone numbers. Callbacks are not verified as coming from Safaricom.
- **Development server only.** `npm start` does not yet resolve the compiled `@/` import paths; use `npm run dev`.
- **Withdrawals are not implemented.** The transactions page has a withdrawal form, but the backend has no matching endpoint.
- **Fixed device settings.** Changing the Wi-Fi network or backend address means re-uploading the firmware.

---

## Roadmap

- [ ] Authenticate the API and verify callbacks
- [ ] Fix the production build
- [ ] Add the withdrawal endpoint
- [ ] Set up Wi-Fi and the backend address without re-uploading firmware
- [ ] Add card payments with Stripe

---

## Extending: Card Payments with Stripe

Stripe is not included in this repository, but it can sit alongside M-Pesa as a second payment route.

<details>
<summary><strong>Show the integration guide</strong></summary>

<br>

1. **Install the SDK** in `backend/`:
   ```bash
   npm install stripe
   ```
2. **Add credentials** to `backend/.env` (get these from the [Stripe Dashboard](https://dashboard.stripe.com/apikeys)):
   ```env
   STRIPE_SECRET_KEY=sk_test_...
   STRIPE_WEBHOOK_SECRET=whsec_...
   ```
3. **Create `backend/src/routes/stripe.ts`** with a Checkout Session endpoint the ESP32 or web client can call:
   ```ts
   import express, { Request, Response } from 'express';
   import Stripe from 'stripe';

   const router = express.Router();
   const stripe = new Stripe(process.env.STRIPE_SECRET_KEY!);

   // POST /api/stripe/checkout, mirrors /api/stkpush's shape (phone/amount in, id out)
   router.post('/checkout', async (req: Request, res: Response) => {
     const { amount } = req.body as { amount: number }; // KES, converted to the smallest currency unit below

     const session = await stripe.checkout.sessions.create({
       mode: 'payment',
       payment_method_types: ['card'],
       line_items: [
         {
           price_data: {
             currency: 'kes',
             product_data: { name: 'PaySpark Entry' },
             unit_amount: Math.round(amount * 100), // Stripe uses the smallest currency unit
           },
           quantity: 1,
         },
       ],
       success_url: `${process.env.CLIENT_ORIGIN}/pay/success?session_id={CHECKOUT_SESSION_ID}`,
       cancel_url: `${process.env.CLIENT_ORIGIN}/pay/cancelled`,
     });

     res.json({ id: session.id, url: session.url });
   });

   export default router;
   ```
4. **Add a webhook route** to receive async payment confirmation, the same role as `/api/stkpush/callback`. Stripe webhooks need the **raw** request body for signature verification, so this route must be registered **before** `express.json()` in `index.ts`:
   ```ts
   app.post(
     '/api/stripe/webhook',
     express.raw({ type: 'application/json' }),
     (req, res) => {
       const sig = req.headers['stripe-signature'] as string;
       let event: Stripe.Event;

       try {
         event = stripe.webhooks.constructEvent(req.body, sig, process.env.STRIPE_WEBHOOK_SECRET!);
       } catch (err: any) {
         return res.status(400).send(`Webhook signature verification failed: ${err.message}`);
       }

       if (event.type === 'checkout.session.completed') {
         // Save to PostgreSQL and emit a socket event, same pattern as the
         // M-Pesa callback handler in routes/mpesa.ts.
       }

       res.json({ received: true });
     }
   );
   app.use(express.json({ limit: '100kb' })); // registered AFTER the raw webhook route
   ```
5. **Reuse the polling pattern**: add a `GET /api/stripe/status/:sessionId` endpoint that mirrors `GET /api/stkpush/status/:checkoutRequestId`, so the ESP32 firmware's existing `pollPaymentStatus()` logic can poll either gateway with only the URL changed.
6. **Test locally** with the [Stripe CLI](https://stripe.com/docs/stripe-cli):
   ```bash
   stripe listen --forward-to localhost:5000/api/stripe/webhook
   stripe trigger checkout.session.completed
   ```
   Use Stripe's [test card `4242 4242 4242 4242`](https://stripe.com/docs/testing) (any future expiry, any CVC) to simulate a successful card payment end-to-end.

</details>

---

## Acknowledgements

- [Safaricom Daraja](https://developer.safaricom.co.ke/) for the M-Pesa API
- The authors of the Arduino libraries listed in [Quick Start](#2-esp32-firmware)
- Wikimedia Commons for the hardware photos:
  - [ESP32 Dev Board](https://commons.wikimedia.org/wiki/File:ESP32_Dev_Board.jpg), CC BY-SA 4.0
  - [Keypad](https://commons.wikimedia.org/wiki/File:Keypad_arduino.jpg), CC BY-SA 4.0
  - [MELT 16x2 LCD](https://commons.wikimedia.org/wiki/File:MELT_16x2_LCD_alphanumeric_display_07(DXO).jpg), CC0
  - [Tower Pro SG90](https://commons.wikimedia.org/wiki/File:Tower_Pro_SG90_micro_servo_motor.jpg), CC BY-SA 4.0
