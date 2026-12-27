#!/usr/bin/env python3
"""Unit and HTTP integration tests for Qubito's minimal Gemini token issuer."""

from __future__ import annotations

from datetime import datetime, timezone
import http.client
import json
import logging
import os
import threading
import unittest
from unittest import mock

import server


class FakeClock:
    def __init__(self, start: float = 1000.0) -> None:
        self.now = start

    def __call__(self) -> float:
        return self.now

    def advance(self, seconds: float) -> None:
        self.now += seconds


class ConfigParsingTests(unittest.TestCase):
    def test_parse_device_tokens_comma_and_json(self) -> None:
        parsed_csv = server.parse_device_tokens("qubito-1:sec-aaa, qubito-2:sec-bbb")
        self.assertEqual(parsed_csv, {"qubito-1": "sec-aaa", "qubito-2": "sec-bbb"})

        parsed_json = server.parse_device_tokens(
            json.dumps({"qubito-cores3-01": "super-secret-1", "qubito-lab": "super-secret-2"})
        )
        self.assertEqual(
            parsed_json,
            {"qubito-cores3-01": "super-secret-1", "qubito-lab": "super-secret-2"},
        )

    def test_from_env_fails_closed_when_secrets_missing(self) -> None:
        with mock.patch.dict(os.environ, {}, clear=True):
            with self.assertRaises(ValueError):
                server.IssuerConfig.from_env()

        with mock.patch.dict(os.environ, {"GEMINI_API_KEY": "test-key"}, clear=True):
            with self.assertRaises(ValueError):
                server.IssuerConfig.from_env()

    def test_from_env_defaults_to_locked_t25_model(self) -> None:
        env = {
            "GEMINI_API_KEY": "test-key-xyz",
            "QUBITO_DEVICE_TOKENS": "qubito-1:dev-secret-1",
        }
        with mock.patch.dict(os.environ, env, clear=True):
            cfg = server.IssuerConfig.from_env()
        self.assertEqual(cfg.gemini_model, "models/gemini-live-1")
        self.assertEqual(cfg.token_uses, 1)
        self.assertEqual(cfg.token_expire_seconds, 1800)
        self.assertEqual(cfg.new_session_expire_seconds, 60)
        self.assertEqual(cfg.port, 8080)

    def test_build_upstream_http_request_targets_v1beta_auth_tokens(self) -> None:
        payload = {"uses": 1, "bidiGenerateContentSetup": {"model": "models/gemini-live-1"}}
        req = server.build_upstream_http_request("secret-api-key-123", payload)
        self.assertEqual(req.full_url, "https://generativelanguage.googleapis.com/v1beta/auth_tokens")
        self.assertEqual(req.get_method(), "POST")
        self.assertEqual(req.get_header("X-goog-api-key"), "secret-api-key-123")
        self.assertEqual(req.get_header("Content-type"), "application/json")
        self.assertEqual(json.loads(req.data.decode("utf-8")), payload)


class TokenIssuerHttpTests(unittest.TestCase):
    API_KEY = "AIza-TEST-SECRET-KEY-DO-NOT-LOG"
    DEV_A_TOKEN = "qubito-device-a-bearer-secret"
    DEV_B_TOKEN = "qubito-device-b-bearer-secret"
    EPHEMERAL_TOKEN = "auth_tokens/ephemeral-secret-99999"

    def setUp(self) -> None:
        self.clock = FakeClock(5000.0)
        self.fixed_utc = datetime(2026, 12, 27, 5, 0, 0, tzinfo=timezone.utc)
        self.upstream_calls: list[tuple[str, dict, float]] = []
        self.upstream_behavior: str = "ok"

        def fake_mint(api_key: str, payload: dict, timeout: float) -> str:
            self.upstream_calls.append((api_key, payload, timeout))
            if self.upstream_behavior == "upstream_500":
                raise server.UpstreamError(500, "Upstream auth_tokens returned HTTP 500")
            return self.EPHEMERAL_TOKEN

        self.config = server.IssuerConfig(
            gemini_api_key=self.API_KEY,
            device_tokens={
                "qubito-a": self.DEV_A_TOKEN,
                "qubito-b": self.DEV_B_TOKEN,
            },
            rate_limit_per_min=2,
            host="127.0.0.1",
            port=0,
        )
        self.app = server.TokenIssuerApp(
            self.config,
            upstream_mint_fn=fake_mint,
            now_utc_fn=lambda: self.fixed_utc,
            monotonic_fn=self.clock,
        )
        self.httpd = server.create_server(self.app)
        self.port = self.httpd.server_address[1]
        self.thread = threading.Thread(
            target=self.httpd.serve_forever, kwargs={"poll_interval": 0.05}, daemon=True
        )
        self.thread.start()

    def tearDown(self) -> None:
        self.httpd.shutdown()
        self.httpd.server_close()
        self.thread.join(timeout=2)

    def _request(
        self,
        method: str,
        path: str,
        *,
        headers: dict[str, str] | None = None,
        body: bytes | None = None,
    ) -> tuple[int, dict[str, str], dict]:
        conn = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        try:
            conn.request(method, path, body=body, headers=headers or {})
            resp = conn.getresponse()
            raw = resp.read().decode("utf-8")
            resp_headers = {k.lower(): v for k, v in resp.getheaders()}
            return resp.status, resp_headers, json.loads(raw)
        finally:
            conn.close()

    def test_healthz_returns_ok_without_secrets(self) -> None:
        status, headers, body = self._request("GET", "/healthz")
        self.assertEqual(status, 200)
        self.assertEqual(headers.get("cache-control"), "no-store")
        self.assertEqual(body["status"], "ok")
        self.assertEqual(body["apiVersion"], "v1beta")
        self.assertEqual(body["model"], "models/gemini-live-1")
        raw_text = json.dumps(body)
        self.assertNotIn(self.API_KEY, raw_text)
        self.assertNotIn(self.DEV_A_TOKEN, raw_text)

    def test_missing_or_invalid_bearer_returns_401(self) -> None:
        for auth in (None, "", "Basic abc", "Bearer wrong-token", f"Token {self.DEV_A_TOKEN}"):
            headers = {"Authorization": auth} if auth is not None else {}
            status, resp_headers, body = self._request(
                "POST", "/v1/gemini/ephemeral-token", headers=headers
            )
            self.assertEqual(status, 401, f"Expected 401 for auth={auth!r}")
            self.assertEqual(resp_headers.get("www-authenticate"), "Bearer")
            self.assertEqual(body["error"], "unauthorized")
        self.assertEqual(len(self.upstream_calls), 0)

    def test_valid_device_mints_constrained_ephemeral_token_and_never_logs_secrets(self) -> None:
        with self.assertLogs("qubito.token_issuer", level=logging.INFO) as captured:
            status, headers, body = self._request(
                "POST",
                "/v1/gemini/ephemeral-token",
                headers={
                    "Authorization": f"Bearer {self.DEV_A_TOKEN}",
                    "Content-Type": "application/json",
                },
                body=json.dumps({"voiceName": "Aoede"}).encode("utf-8"),
            )

        self.assertEqual(status, 200)
        self.assertEqual(headers.get("cache-control"), "no-store")
        self.assertEqual(body["token"], self.EPHEMERAL_TOKEN)
        self.assertEqual(body["wsUrl"], server.GEMINI_LIVE_CONSTRAINED_WS_URL)
        self.assertEqual(body["authHeaderName"], "Authorization")
        self.assertEqual(body["authHeaderPrefix"], "Token ")
        self.assertEqual(body["model"], "models/gemini-live-1")
        self.assertEqual(body["apiVersion"], "v1beta")
        self.assertEqual(body["uses"], 1)
        self.assertEqual(body["expireTime"], "2026-12-27T05:30:00Z")
        self.assertEqual(body["newSessionExpireTime"], "2026-12-27T05:01:00Z")
        self.assertEqual(body["inputAudio"]["sampleRateHz"], 16000)
        self.assertEqual(body["outputAudio"]["sampleRateHz"], 24000)

        # Verify exact constrained upstream payload sent to /v1beta/auth_tokens.
        self.assertEqual(len(self.upstream_calls), 1)
        sent_key, sent_payload, _ = self.upstream_calls[0]
        self.assertEqual(sent_key, self.API_KEY)
        self.assertEqual(sent_payload["uses"], 1)
        self.assertEqual(sent_payload["expireTime"], "2026-12-27T05:30:00Z")
        self.assertEqual(sent_payload["newSessionExpireTime"], "2026-12-27T05:01:00Z")
        self.assertNotIn("fieldMask", sent_payload)
        setup = sent_payload["bidiGenerateContentSetup"]
        self.assertEqual(setup["model"], "models/gemini-live-1")
        self.assertEqual(setup["generationConfig"]["responseModalities"], ["AUDIO"])
        self.assertEqual(
            setup["generationConfig"]["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"][
                "voiceName"
            ],
            "Aoede",
        )
        self.assertEqual(setup["inputAudioTranscription"], {})
        self.assertEqual(setup["outputAudioTranscription"], {})

        # Secret hygiene: logs must never contain API key, device token, or ephemeral token.
        combined_logs = "\n".join(captured.output)
        self.assertIn("device=qubito-a", combined_logs)
        self.assertIn("outcome=issued", combined_logs)
        self.assertNotIn(self.API_KEY, combined_logs)
        self.assertNotIn(self.DEV_A_TOKEN, combined_logs)
        self.assertNotIn(self.EPHEMERAL_TOKEN, combined_logs)

    def test_client_cannot_override_model_or_disabled_system_instruction(self) -> None:
        headers = {
            "Authorization": f"Bearer {self.DEV_A_TOKEN}",
            "Content-Type": "application/json",
        }
        status, _, body = self._request(
            "POST",
            "/v1/gemini/ephemeral-token",
            headers=headers,
            body=json.dumps({"model": "models/gemini-3.8-live"}).encode("utf-8"),
        )
        self.assertEqual(status, 400)
        self.assertEqual(body["error"], "bad_request")

        status2, _, body2 = self._request(
            "POST",
            "/v1/gemini/ephemeral-token",
            headers=headers,
            body=json.dumps({"systemInstruction": "override attempt"}).encode("utf-8"),
        )
        self.assertEqual(status2, 400)
        self.assertEqual(body2["error"], "bad_request")
        self.assertEqual(len(self.upstream_calls), 0)

    def test_rate_limit_is_enforced_per_device(self) -> None:
        headers_a = {"Authorization": f"Bearer {self.DEV_A_TOKEN}"}
        headers_b = {"Authorization": f"Bearer {self.DEV_B_TOKEN}"}

        self.assertEqual(self._request("POST", "/v1/gemini/ephemeral-token", headers=headers_a)[0], 200)
        self.assertEqual(self._request("POST", "/v1/gemini/ephemeral-token", headers=headers_a)[0], 200)

        status_3, resp_headers_3, body_3 = self._request(
            "POST", "/v1/gemini/ephemeral-token", headers=headers_a
        )
        self.assertEqual(status_3, 429)
        self.assertEqual(body_3["error"], "rate_limited")
        self.assertIn("retry-after", resp_headers_3)

        # Device B has its own quota bucket and must still succeed.
        self.assertEqual(self._request("POST", "/v1/gemini/ephemeral-token", headers=headers_b)[0], 200)

        # Advancing clock past 60s window re-allows Device A.
        self.clock.advance(61.0)
        self.assertEqual(self._request("POST", "/v1/gemini/ephemeral-token", headers=headers_a)[0], 200)

    def test_upstream_failure_returns_safe_502(self) -> None:
        self.upstream_behavior = "upstream_500"
        status, _, body = self._request(
            "POST",
            "/v1/gemini/ephemeral-token",
            headers={"Authorization": f"Bearer {self.DEV_A_TOKEN}"},
        )
        self.assertEqual(status, 502)
        self.assertEqual(body["error"], "upstream_error")
        self.assertNotIn(self.API_KEY, json.dumps(body))

    def test_oversized_payload_rejected_with_413(self) -> None:
        big_body = b"{" + (b" " * (server.MAX_REQUEST_BODY_BYTES + 10)) + b"}"
        status, _, body = self._request(
            "POST",
            "/v1/gemini/ephemeral-token",
            headers={
                "Authorization": f"Bearer {self.DEV_A_TOKEN}",
                "Content-Type": "application/json",
            },
            body=big_body,
        )
        self.assertEqual(status, 413)
        self.assertEqual(body["error"], "payload_too_large")

    def test_method_and_route_guards(self) -> None:
        self.assertEqual(self._request("GET", "/v1/gemini/ephemeral-token")[0], 405)
        self.assertEqual(self._request("GET", "/unknown")[0], 404)
        self.assertEqual(self._request("POST", "/unknown")[0], 404)


if __name__ == "__main__":
    unittest.main()
