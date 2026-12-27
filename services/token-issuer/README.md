# Qubito Minimal Gemini Token Issuer (C1 / T25 + T28)

A tiny, **auth-only** HTTP service that mints short-lived, constrained ephemeral tokens for Qubito's **Direct Cloud AI (Gemini Live)** voice mode.

## Architectural Boundary (Important)

- **What this service does:** Holds your long-lived `GEMINI_API_KEY` safely off the robot, verifies Qubito's per-device bearer token, calls Google's `POST /v1beta/auth_tokens` endpoint locked to `models/gemini-live-1` (`AUDIO` output), and returns a short-lived ephemeral token to Qubito.
- **What this service does NOT do:**
  - It **never** proxies microphone audio, speaker audio, or WebSockets. Once Qubito receives the ephemeral token in RAM, Qubito connects **directly** to Google Gemini Live over WSS/TLS.
  - It is **NOT** the Phase D **Qubito Local AI Gateway**. When you build Qubito Gateway next week, the gateway will remain a separate service path (`Local AI Gateway`).
- **Zero runtime dependencies:** Uses Python 3.12 standard library only, so the exact same `server.py` runs locally on your Mac / `superPi` today and deploys cleanly to **Google Cloud Run** whenever you are ready to move it to the cloud.

---

## Locked T25 / T28 Contract

| Parameter | Locked Value |
|---|---|
| Model | `models/gemini-live-1` |
| API Version | `v1beta` |
| Token Mint Endpoint | `POST https://generativelanguage.googleapis.com/v1beta/auth_tokens` |
| Device Live WSS Endpoint | `wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained` |
| WSS Auth Header | `Authorization: Token <ephemeral-token>` (kept out of URLs and logs) |
| Input Audio | 16 kHz mono signed 16-bit PCM (`audio/pcm;rate=16000`) |
| Output Audio | 24 kHz mono signed 16-bit PCM (`audio/pcm;rate=24000`, native CoreS3 codec rate) |
| Ephemeral Token Scope | `uses=1`, `newSessionExpireTime=60s`, `expireTime=1800s`, server-locked `model` and `responseModalities=["AUDIO"]` |

---

## Option A — Run Locally on Mac or `superPi` (2 Minutes)

1. Generate a strong random bearer token for your CoreS3 robot:

```bash
python3 -c "import secrets; print(secrets.token_urlsafe(32))"
```

2. Start the server (replace the placeholders with your real Gemini API key and the random token from step 1):

```bash
cd services/token-issuer
GEMINI_API_KEY="your-gemini-api-key" \
QUBITO_DEVICE_TOKENS="qubito-cores3-01:your-generated-device-secret" \
python3 server.py
```

3. Verify it is healthy:

```bash
curl http://127.0.0.1:8080/healthz
```

4. Optional — run the live desktop smoke test (verifies token minting, `v1beta` `BidiGenerateContentConstrained` handshake, `setupComplete`, and raw output audio MIME metadata):

```bash
QUBITO_ISSUER_URL="http://127.0.0.1:8080" \
QUBITO_DEVICE_TOKEN="your-generated-device-secret" \
python3 services/token-issuer/smoke_test_gemini_live.py
```

*(Install `websockets` via `python3 -m pip install websockets` if you want the script to also open the live WebSocket and verify returned audio metadata.)*

> **Local LAN security note:** When running on your home LAN (`http://<mac-or-superpi-ip>:8080`), only expose it on your trusted local Wi-Fi network. When moving off local LAN or accessing from anywhere, deploy to Google Cloud Run (Option B) for automatic HTTPS/TLS.

---

## Option B — Deploy to Google Cloud Run (Same Code, Automatic HTTPS)

The included [`Dockerfile`](./Dockerfile) runs `server.py` as a non-root user and honors Cloud Run's `$PORT` environment variable automatically.

Recommended production setup stores `GEMINI_API_KEY` and `QUBITO_DEVICE_TOKENS` in **Google Cloud Secret Manager** rather than plaintext command flags:

```bash
# 1. Create secrets once in your GCP project
printf '%s' "your-gemini-api-key" | gcloud secrets create qubito-gemini-api-key --data-file=-
printf '%s' "qubito-cores3-01:your-generated-device-secret" | gcloud secrets create qubito-device-tokens --data-file=-

# 2. Deploy directly from source to Cloud Run (HTTPS automatic, scales to zero)
gcloud run deploy qubito-token-issuer \
  --source services/token-issuer \
  --region us-central1 \
  --allow-unauthenticated \
  --set-secrets GEMINI_API_KEY=qubito-gemini-api-key:latest,QUBITO_DEVICE_TOKENS=qubito-device-tokens:latest
```

> Why `--allow-unauthenticated` on Cloud Run? Because the ESP32-S3 robot authenticates at the application layer with `Authorization: Bearer <device-secret>` (constant-time verified + per-device rate limited) instead of requiring a Google Cloud IAM OAuth flow on the microcontroller.

---

## Rotating or Revoking a Device Token

1. Generate a new device secret for `qubito-cores3-01`.
2. Update `QUBITO_DEVICE_TOKENS` (locally or by adding a new Secret Manager version in Cloud Run) and restart/redeploy.
3. Any revoked device immediately receives HTTP `401 Unauthorized` and cannot mint new ephemeral tokens. Any previously minted ephemeral token expires automatically within `TOKEN_EXPIRE_SECONDS` (default 30 minutes).

---

## HTTP API Contract (Used by CoreS3 Firmware in PR #4)

### `GET /healthz`
Returns `200 OK`:
```json
{
  "status": "ok",
  "service": "qubito-token-issuer",
  "apiVersion": "v1beta",
  "model": "models/gemini-live-1"
}
```

### `POST /v1/gemini/ephemeral-token`
- **Header:** `Authorization: Bearer <device-secret>`
- **Body (optional JSON object):** `{}` or `{"voiceName": "Aoede", "enableInputTranscription": true, "enableOutputTranscription": true}`
- **Response (`200 OK`, `Cache-Control: no-store`):**
```json
{
  "token": "<ephemeral-token>",
  "wsUrl": "wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContentConstrained",
  "authHeaderName": "Authorization",
  "authHeaderPrefix": "Token ",
  "model": "models/gemini-live-1",
  "apiVersion": "v1beta",
  "uses": 1,
  "expireTime": "2026-12-27T05:30:00Z",
  "newSessionExpireTime": "2026-12-27T05:01:00Z",
  "inputAudio": {
    "encoding": "pcm_s16le",
    "mimeType": "audio/pcm;rate=16000",
    "sampleRateHz": 16000,
    "channels": 1
  },
  "outputAudio": {
    "encoding": "pcm_s16le",
    "mimeType": "audio/pcm;rate=24000",
    "sampleRateHz": 24000,
    "channels": 1
  }
}
```

## Running Unit Tests

```bash
python3 -m unittest discover -s services/token-issuer -v
```
