#!/usr/bin/env python3
"""Optional desktop smoke test for T25 / T28 / G-09.

Calls a running Qubito token issuer to mint a constrained ephemeral token,
connects directly to Gemini Live (v1beta BidiGenerateContentConstrained) using
Authorization: Token <ephemeral-token>, verifies setupComplete, optionally sends
a short text prompt, and inspects raw returned audio MIME metadata (closing G-09
on desktop without persisting or printing any secrets).

Usage:
    QUBITO_ISSUER_URL=http://127.0.0.1:8080 \
    QUBITO_DEVICE_TOKEN=<your-device-secret> \
    python3 services/token-issuer/smoke_test_gemini_live.py

Optional dependency for WebSocket check:
    python3 -m pip install websockets
"""

from __future__ import annotations

import asyncio
import base64
import json
import os
import sys
import urllib.error
import urllib.request


def fetch_ephemeral_token(issuer_url: str, device_token: str) -> dict:
    url = issuer_url.rstrip("/") + "/v1/gemini/ephemeral-token"
    req = urllib.request.Request(
        url=url,
        data=b"{}",
        method="POST",
        headers={
            "Content-Type": "application/json",
            "Authorization": f"Bearer {device_token}",
        },
    )
    try:
        with urllib.request.urlopen(req, timeout=15) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        print(f"ERROR: Issuer returned HTTP {exc.code}", file=sys.stderr)
        sys.exit(1)
    except urllib.error.URLError as exc:
        print(f"ERROR: Could not reach issuer at {url}: {exc.reason}", file=sys.stderr)
        sys.exit(1)


async def run_ws_smoke_test(mint_response: dict, send_prompt: bool) -> None:
    try:
        import websockets  # type: ignore
    except ImportError:
        print(
            "Token minting succeeded (redacted). Install 'websockets' "
            "(pip install websockets) to also test the live Gemini WSS handshake."
        )
        return

    ws_url = mint_response["wsUrl"]
    auth_header = mint_response["authHeaderName"]
    auth_value = mint_response["authHeaderPrefix"] + mint_response["token"]
    model = mint_response["model"]

    print(f"Connecting to {ws_url} (model={model}, auth header={auth_header}: Token <redacted>)")

    async with websockets.connect(
        ws_url,
        additional_headers={auth_header: auth_value},
        open_timeout=15,
        close_timeout=5,
    ) as ws:
        # Send minimal setup message matching the locked model; the constrained
        # ephemeral token enforces model and AUDIO response modality server-side.
        await ws.send(json.dumps({"setup": {"model": model}}))

        setup_raw = await asyncio.wait_for(ws.recv(), timeout=15)
        setup_msg = json.loads(setup_raw)
        if "setupComplete" not in setup_msg:
            print(f"ERROR: Expected setupComplete, got keys={list(setup_msg.keys())}", file=sys.stderr)
            sys.exit(2)
        print("OK: Received setupComplete over v1beta BidiGenerateContentConstrained")

        if not send_prompt:
            return

        await ws.send(
            json.dumps(
                {
                    "clientContent": {
                        "turns": [
                            {
                                "role": "user",
                                "parts": [
                                    {"text": "Say hello to Qubito in five short words."}
                                ],
                            }
                        ],
                        "turnComplete": True,
                    }
                }
            )
        )

        audio_chunks = 0
        audio_bytes = 0
        observed_mime_types: set[str] = set()
        output_transcripts: list[str] = []

        while True:
            raw = await asyncio.wait_for(ws.recv(), timeout=20)
            msg = json.loads(raw)
            server_content = msg.get("serverContent")
            if not isinstance(server_content, dict):
                continue

            out_tr = server_content.get("outputTranscription")
            if isinstance(out_tr, dict) and out_tr.get("text"):
                output_transcripts.append(str(out_tr["text"]))

            model_turn = server_content.get("modelTurn")
            if isinstance(model_turn, dict):
                for part in model_turn.get("parts", []):
                    inline = part.get("inlineData") if isinstance(part, dict) else None
                    if isinstance(inline, dict) and inline.get("data"):
                        mime = str(inline.get("mimeType", ""))
                        if mime:
                            observed_mime_types.add(mime)
                        decoded = base64.b64decode(inline["data"])
                        audio_chunks += 1
                        audio_bytes += len(decoded)

            if server_content.get("turnComplete"):
                break

        print(
            "OK: Turn completed | "
            f"audio_chunks={audio_chunks} | audio_bytes={audio_bytes} | "
            f"observed_mime_types={sorted(observed_mime_types)}"
        )
        if output_transcripts:
            print(f"OK: Output transcription: {''.join(output_transcripts).strip()}")


def main() -> None:
    issuer_url = os.environ.get("QUBITO_ISSUER_URL", "http://127.0.0.1:8080").strip()
    device_token = os.environ.get("QUBITO_DEVICE_TOKEN", "").strip()
    if not device_token:
        print("ERROR: Set QUBITO_DEVICE_TOKEN in the environment.", file=sys.stderr)
        sys.exit(1)

    send_prompt = os.environ.get("QUBITO_SMOKE_PROMPT", "1").strip().lower() not in (
        "0",
        "false",
        "no",
    )

    mint_response = fetch_ephemeral_token(issuer_url, device_token)
    print(
        "OK: Minted ephemeral token | "
        f"model={mint_response.get('model')} | "
        f"apiVersion={mint_response.get('apiVersion')} | "
        f"uses={mint_response.get('uses')} | "
        f"expireTime={mint_response.get('expireTime')} | "
        f"token=<redacted len={len(str(mint_response.get('token', '')))}>"
    )

    asyncio.run(run_ws_smoke_test(mint_response, send_prompt=send_prompt))


if __name__ == "__main__":
    main()
