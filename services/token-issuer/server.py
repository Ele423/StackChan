#!/usr/bin/env python3
"""Minimal auth-only Gemini Live ephemeral token issuer for Qubito (T25 / T28).

Architecture role:
  - Narrow credential service for Direct Cloud AI (NOT a media proxy, NOT Phase D
    Qubito Local AI Gateway).
  - Holds the long-lived GEMINI_API_KEY server-side only.
  - Authenticates Qubito devices via per-device bearer tokens (constant-time).
  - Mints short-lived, single-use, setup-constrained ephemeral tokens from
    Google Gemini Developer API POST /v1beta/auth_tokens locked to
    models/gemini-live-1 with AUDIO output modality.
  - Runs identically on local LAN (macOS / superPi) and Google Cloud Run
    using Python 3.12 standard library only (zero third-party runtime deps).
"""

from __future__ import annotations

import collections
from dataclasses import dataclass
from datetime import datetime, timedelta, timezone
import hmac
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import logging
import os
import re
import ssl
import threading
import time
from typing import Any, Callable
import urllib.error
import urllib.request

GEMINI_API_BASE_URL = "https://generativelanguage.googleapis.com"
GEMINI_AUTH_TOKENS_PATH = "/v1beta/auth_tokens"
GEMINI_LIVE_CONSTRAINED_WS_URL = (
    "wss://generativelanguage.googleapis.com/ws/"
    "google.ai.generativelanguage.v1beta.GenerativeService."
    "BidiGenerateContentConstrained"
)
GEMINI_API_VERSION = "v1beta"
DEFAULT_GEMINI_MODEL = "models/gemini-live-1"

MAX_REQUEST_BODY_BYTES = 8192
MAX_SYSTEM_INSTRUCTION_CHARS = 2000
VOICE_NAME_RE = re.compile(r"^[A-Za-z0-9_-]{1,64}$")
DEVICE_ID_RE = re.compile(r"^[A-Za-z0-9._-]{1,64}$")

LOGGER = logging.getLogger("qubito.token_issuer")


class UpstreamError(Exception):
    """Raised when Google /v1beta/auth_tokens fails or returns invalid data."""

    def __init__(self, status_code: int, safe_reason: str) -> None:
        super().__init__(safe_reason)
        self.status_code = status_code
        self.safe_reason = safe_reason


def _parse_bool_env(name: str, default: bool) -> bool:
    raw = os.environ.get(name)
    if raw is None or raw.strip() == "":
        return default
    lowered = raw.strip().lower()
    if lowered in ("1", "true", "yes", "on"):
        return True
    if lowered in ("0", "false", "no", "off"):
        return False
    raise ValueError(f"Invalid boolean for {name}: {raw!r}")


def _parse_int_env(name: str, default: int, min_val: int, max_val: int) -> int:
    raw = os.environ.get(name)
    if raw is None or raw.strip() == "":
        return default
    try:
        value = int(raw.strip())
    except ValueError as exc:
        raise ValueError(f"Invalid integer for {name}") from exc
    if value < min_val or value > max_val:
        raise ValueError(f"{name} must be between {min_val} and {max_val}")
    return value


def _parse_float_env(name: str, default: float, min_val: float, max_val: float) -> float:
    raw = os.environ.get(name)
    if raw is None or raw.strip() == "":
        return default
    try:
        value = float(raw.strip())
    except ValueError as exc:
        raise ValueError(f"Invalid float for {name}") from exc
    if value < min_val or value > max_val:
        raise ValueError(f"{name} must be between {min_val} and {max_val}")
    return value


def parse_device_tokens(raw: str) -> dict[str, str]:
    """Parse QUBITO_DEVICE_TOKENS from JSON object or 'id:secret,id2:secret2'."""
    text = (raw or "").strip()
    if not text:
        raise ValueError("QUBITO_DEVICE_TOKENS must be set and non-empty")

    mapping: dict[str, str] = {}
    if text.startswith("{"):
        try:
            parsed = json.loads(text)
        except json.JSONDecodeError as exc:
            raise ValueError("QUBITO_DEVICE_TOKENS is invalid JSON") from exc
        if not isinstance(parsed, dict):
            raise ValueError("QUBITO_DEVICE_TOKENS JSON must be an object mapping device_id to token")
        for key, value in parsed.items():
            if not isinstance(key, str) or not isinstance(value, str):
                raise ValueError("QUBITO_DEVICE_TOKENS entries must map string device_id to string token")
            device_id = key.strip()
            token = value.strip()
            if not device_id or not token:
                raise ValueError("QUBITO_DEVICE_TOKENS entries cannot have blank device_id or token")
            if not DEVICE_ID_RE.match(device_id):
                raise ValueError(f"Invalid device_id format: {device_id!r}")
            mapping[device_id] = token
    else:
        for item in text.split(","):
            entry = item.strip()
            if not entry:
                continue
            if ":" not in entry:
                raise ValueError("QUBITO_DEVICE_TOKENS comma entries must use 'device_id:secret' format")
            device_id, token = entry.split(":", 1)
            device_id = device_id.strip()
            token = token.strip()
            if not device_id or not token:
                raise ValueError("QUBITO_DEVICE_TOKENS entries cannot have blank device_id or token")
            if not DEVICE_ID_RE.match(device_id):
                raise ValueError(f"Invalid device_id format: {device_id!r}")
            if device_id in mapping:
                raise ValueError(f"Duplicate device_id in QUBITO_DEVICE_TOKENS: {device_id!r}")
            mapping[device_id] = token

    if not mapping:
        raise ValueError("QUBITO_DEVICE_TOKENS must define at least one device")
    return mapping


def normalize_model_name(model: str) -> str:
    cleaned = (model or "").strip()
    if not cleaned:
        return DEFAULT_GEMINI_MODEL
    if not cleaned.startswith("models/"):
        cleaned = f"models/{cleaned}"
    if not re.match(r"^models/[A-Za-z0-9._-]+$", cleaned):
        raise ValueError(f"Invalid GEMINI_MODEL format: {model!r}")
    return cleaned


@dataclass(frozen=True)
class IssuerConfig:
    gemini_api_key: str
    device_tokens: dict[str, str]
    gemini_model: str = DEFAULT_GEMINI_MODEL
    default_voice_name: str = ""
    default_system_instruction: str = ""
    allow_client_voice_override: bool = True
    allow_client_system_instruction: bool = False
    token_uses: int = 1
    token_expire_seconds: int = 1800
    new_session_expire_seconds: int = 60
    rate_limit_per_min: int = 20
    upstream_timeout_seconds: float = 10.0
    host: str = "0.0.0.0"
    port: int = 8080

    @classmethod
    def from_env(cls) -> "IssuerConfig":
        api_key = os.environ.get("GEMINI_API_KEY", "").strip()
        if not api_key:
            raise ValueError("GEMINI_API_KEY must be set and non-empty")

        device_tokens = parse_device_tokens(os.environ.get("QUBITO_DEVICE_TOKENS", ""))
        model = normalize_model_name(os.environ.get("GEMINI_MODEL", DEFAULT_GEMINI_MODEL))

        default_voice = os.environ.get("GEMINI_VOICE_NAME", "").strip()
        if default_voice and not VOICE_NAME_RE.match(default_voice):
            raise ValueError("GEMINI_VOICE_NAME has invalid format")

        default_sys = os.environ.get("GEMINI_SYSTEM_INSTRUCTION", "").strip()
        if len(default_sys) > MAX_SYSTEM_INSTRUCTION_CHARS:
            raise ValueError(
                f"GEMINI_SYSTEM_INSTRUCTION exceeds {MAX_SYSTEM_INSTRUCTION_CHARS} characters"
            )

        token_expire_seconds = _parse_int_env("TOKEN_EXPIRE_SECONDS", 1800, 60, 71400)
        new_session_expire_seconds = _parse_int_env(
            "NEW_SESSION_EXPIRE_SECONDS", 60, 15, min(600, token_expire_seconds)
        )

        return cls(
            gemini_api_key=api_key,
            device_tokens=device_tokens,
            gemini_model=model,
            default_voice_name=default_voice,
            default_system_instruction=default_sys,
            allow_client_voice_override=_parse_bool_env("ALLOW_CLIENT_VOICE_OVERRIDE", True),
            allow_client_system_instruction=_parse_bool_env(
                "ALLOW_CLIENT_SYSTEM_INSTRUCTION", False
            ),
            token_uses=_parse_int_env("TOKEN_USES", 1, 1, 5),
            token_expire_seconds=token_expire_seconds,
            new_session_expire_seconds=new_session_expire_seconds,
            rate_limit_per_min=_parse_int_env("RATE_LIMIT_PER_MIN", 20, 1, 1000),
            upstream_timeout_seconds=_parse_float_env("UPSTREAM_TIMEOUT_SECONDS", 10.0, 1.0, 60.0),
            host=os.environ.get("HOST", "0.0.0.0").strip() or "0.0.0.0",
            port=_parse_int_env("PORT", 8080, 0, 65535),
        )


class DeviceRegistry:
    """Constant-time per-device bearer token verifier."""

    def __init__(self, device_tokens: dict[str, str]) -> None:
        self._entries = tuple((device_id, token.encode("utf-8")) for device_id, token in device_tokens.items())

    def authenticate_authorization_header(self, auth_header: str | None) -> str | None:
        if not auth_header:
            return None
        parts = auth_header.strip().split(None, 1)
        if len(parts) != 2 or parts[0].lower() != "bearer":
            return None
        presented = parts[1].strip()
        if not presented:
            return None
        presented_bytes = presented.encode("utf-8")

        matched_device: str | None = None
        for device_id, expected_bytes in self._entries:
            if hmac.compare_digest(presented_bytes, expected_bytes):
                matched_device = device_id
        return matched_device


class SlidingWindowRateLimiter:
    """Thread-safe per-device sliding-window rate limiter."""

    def __init__(
        self,
        max_requests: int,
        window_seconds: float = 60.0,
        clock: Callable[[], float] = time.monotonic,
    ) -> None:
        self._max_requests = max_requests
        self._window_seconds = window_seconds
        self._clock = clock
        self._lock = threading.Lock()
        self._events: dict[str, collections.deque[float]] = {}

    def allow(self, key: str) -> tuple[bool, int]:
        now = self._clock()
        cutoff = now - self._window_seconds
        with self._lock:
            bucket = self._events.setdefault(key, collections.deque())
            while bucket and bucket[0] <= cutoff:
                bucket.popleft()
            if len(bucket) >= self._max_requests:
                retry_after = max(1, int(self._window_seconds - (now - bucket[0])) + 1)
                return False, retry_after
            bucket.append(now)
            return True, 0


def format_rfc3339_utc(dt: datetime) -> str:
    return dt.astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def build_auth_token_payload(
    config: IssuerConfig,
    *,
    now_utc: datetime,
    voice_name: str = "",
    system_instruction: str = "",
    enable_input_transcription: bool = True,
    enable_output_transcription: bool = True,
) -> tuple[dict[str, Any], str, str]:
    """Build the Google POST /v1beta/auth_tokens request body."""
    expire_time = format_rfc3339_utc(now_utc + timedelta(seconds=config.token_expire_seconds))
    new_session_expire_time = format_rfc3339_utc(
        now_utc + timedelta(seconds=config.new_session_expire_seconds)
    )

    generation_config: dict[str, Any] = {
        "responseModalities": ["AUDIO"],
    }
    if voice_name:
        generation_config["speechConfig"] = {
            "voiceConfig": {
                "prebuiltVoiceConfig": {
                    "voiceName": voice_name,
                }
            }
        }

    setup: dict[str, Any] = {
        "model": config.gemini_model,
        "generationConfig": generation_config,
    }
    if enable_input_transcription:
        setup["inputAudioTranscription"] = {}
    if enable_output_transcription:
        setup["outputAudioTranscription"] = {}
    if system_instruction:
        setup["systemInstruction"] = {
            "parts": [{"text": system_instruction}],
        }

    # Leaving fieldMask unset while providing bidiGenerateContentSetup locks the
    # entire Live session setup server-side so the device cannot widen model or
    # modality permissions.
    payload: dict[str, Any] = {
        "uses": config.token_uses,
        "expireTime": expire_time,
        "newSessionExpireTime": new_session_expire_time,
        "bidiGenerateContentSetup": setup,
    }
    return payload, expire_time, new_session_expire_time


def build_upstream_http_request(api_key: str, payload: dict[str, Any]) -> urllib.request.Request:
    url = f"{GEMINI_API_BASE_URL}{GEMINI_AUTH_TOKENS_PATH}"
    body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
    return urllib.request.Request(
        url=url,
        data=body,
        method="POST",
        headers={
            "Content-Type": "application/json",
            "Accept": "application/json",
            "x-goog-api-key": api_key,
        },
    )


def mint_google_ephemeral_token(
    api_key: str,
    payload: dict[str, Any],
    timeout_seconds: float,
) -> str:
    """Call Google Gemini Developer API /v1beta/auth_tokens over TLS."""
    req = build_upstream_http_request(api_key, payload)
    ssl_ctx = ssl.create_default_context()
    try:
        with urllib.request.urlopen(req, timeout=timeout_seconds, context=ssl_ctx) as resp:
            status = getattr(resp, "status", 200)
            raw_body = resp.read(65536)
    except urllib.error.HTTPError as exc:
        # Never forward raw upstream error text or headers to avoid accidental
        # credential echoes; report only the HTTP status code.
        raise UpstreamError(exc.code, f"Upstream auth_tokens returned HTTP {exc.code}") from None
    except urllib.error.URLError:
        raise UpstreamError(0, "Upstream auth_tokens network error") from None
    except TimeoutError:
        raise UpstreamError(0, "Upstream auth_tokens request timed out") from None

    if status < 200 or status >= 300:
        raise UpstreamError(status, f"Upstream auth_tokens returned HTTP {status}")

    try:
        parsed = json.loads(raw_body.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError):
        raise UpstreamError(status, "Upstream auth_tokens returned non-JSON response") from None

    token_name = parsed.get("name") if isinstance(parsed, dict) else None
    if not isinstance(token_name, str) or not token_name.strip():
        raise UpstreamError(status, "Upstream auth_tokens response missing token name")
    return token_name.strip()


UpstreamMintFn = Callable[[str, dict[str, Any], float], str]


class TokenIssuerApp:
    """Core application state shared across HTTP handler threads."""

    def __init__(
        self,
        config: IssuerConfig,
        *,
        upstream_mint_fn: UpstreamMintFn = mint_google_ephemeral_token,
        now_utc_fn: Callable[[], datetime] = lambda: datetime.now(timezone.utc),
        monotonic_fn: Callable[[], float] = time.monotonic,
    ) -> None:
        self.config = config
        self.devices = DeviceRegistry(config.device_tokens)
        self.rate_limiter = SlidingWindowRateLimiter(
            max_requests=config.rate_limit_per_min,
            window_seconds=60.0,
            clock=monotonic_fn,
        )
        self.upstream_mint_fn = upstream_mint_fn
        self.now_utc_fn = now_utc_fn
        self.monotonic_fn = monotonic_fn

    def validate_client_options(self, body: dict[str, Any]) -> tuple[str, str, bool, bool]:
        allowed_keys = {
            "voiceName",
            "systemInstruction",
            "enableInputTranscription",
            "enableOutputTranscription",
        }
        unknown = sorted(set(body.keys()) - allowed_keys)
        if unknown:
            raise ValueError(f"Unsupported request field(s): {', '.join(unknown)}")

        voice_name = self.config.default_voice_name
        if "voiceName" in body and body["voiceName"] is not None:
            if not self.config.allow_client_voice_override:
                raise ValueError("Client voiceName override is disabled")
            raw_voice = body["voiceName"]
            if not isinstance(raw_voice, str) or not VOICE_NAME_RE.match(raw_voice.strip()):
                raise ValueError("voiceName must match ^[A-Za-z0-9_-]{1,64}$")
            voice_name = raw_voice.strip()

        system_instruction = self.config.default_system_instruction
        if "systemInstruction" in body and body["systemInstruction"] is not None:
            if not self.config.allow_client_system_instruction:
                raise ValueError("Client systemInstruction override is disabled")
            raw_sys = body["systemInstruction"]
            if not isinstance(raw_sys, str) or len(raw_sys.strip()) > MAX_SYSTEM_INSTRUCTION_CHARS:
                raise ValueError(
                    f"systemInstruction must be a string up to {MAX_SYSTEM_INSTRUCTION_CHARS} chars"
                )
            system_instruction = raw_sys.strip()

        enable_in = True
        if "enableInputTranscription" in body:
            if not isinstance(body["enableInputTranscription"], bool):
                raise ValueError("enableInputTranscription must be a boolean")
            enable_in = body["enableInputTranscription"]

        enable_out = True
        if "enableOutputTranscription" in body:
            if not isinstance(body["enableOutputTranscription"], bool):
                raise ValueError("enableOutputTranscription must be a boolean")
            enable_out = body["enableOutputTranscription"]

        return voice_name, system_instruction, enable_in, enable_out

    def issue_token(self, device_id: str, body: dict[str, Any]) -> dict[str, Any]:
        voice_name, system_instruction, enable_in, enable_out = self.validate_client_options(body)
        payload, expire_time, new_session_expire_time = build_auth_token_payload(
            self.config,
            now_utc=self.now_utc_fn(),
            voice_name=voice_name,
            system_instruction=system_instruction,
            enable_input_transcription=enable_in,
            enable_output_transcription=enable_out,
        )
        token = self.upstream_mint_fn(
            self.config.gemini_api_key,
            payload,
            self.config.upstream_timeout_seconds,
        )
        return {
            "token": token,
            "wsUrl": GEMINI_LIVE_CONSTRAINED_WS_URL,
            "authHeaderName": "Authorization",
            "authHeaderPrefix": "Token ",
            "model": self.config.gemini_model,
            "apiVersion": GEMINI_API_VERSION,
            "uses": self.config.token_uses,
            "expireTime": expire_time,
            "newSessionExpireTime": new_session_expire_time,
            "inputAudio": {
                "encoding": "pcm_s16le",
                "mimeType": "audio/pcm;rate=16000",
                "sampleRateHz": 16000,
                "channels": 1,
            },
            "outputAudio": {
                "encoding": "pcm_s16le",
                "mimeType": "audio/pcm;rate=24000",
                "sampleRateHz": 24000,
                "channels": 1,
            },
        }


def make_handler_class(app: TokenIssuerApp) -> type[BaseHTTPRequestHandler]:
    class TokenIssuerHandler(BaseHTTPRequestHandler):
        server_version = "QubitoTokenIssuer/1.0"
        sys_version = ""

        def log_message(self, format: str, *args: Any) -> None:  # noqa: A002
            # Suppress BaseHTTPRequestHandler's default stderr logger to avoid
            # leaking raw paths/query strings; structured redaction-safe logging
            # is emitted explicitly per handled request.
            return

        def _path_only(self) -> str:
            return self.path.split("?", 1)[0]

        def _send_json(
            self,
            status: int,
            payload: dict[str, Any],
            *,
            extra_headers: dict[str, str] | None = None,
        ) -> None:
            encoded = json.dumps(payload, separators=(",", ":")).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(encoded)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("Pragma", "no-cache")
            self.send_header("X-Content-Type-Options", "nosniff")
            if extra_headers:
                for key, value in extra_headers.items():
                    self.send_header(key, value)
            self.end_headers()
            self.wfile.write(encoded)

        def do_GET(self) -> None:  # noqa: N802
            started = app.monotonic_fn()
            path = self._path_only()
            if path == "/healthz":
                self._send_json(
                    HTTPStatus.OK,
                    {
                        "status": "ok",
                        "service": "qubito-token-issuer",
                        "apiVersion": GEMINI_API_VERSION,
                        "model": app.config.gemini_model,
                    },
                )
                self._log_event("GET", path, HTTPStatus.OK, "public", started, "ok")
                return

            if path == "/v1/gemini/ephemeral-token":
                self._send_json(
                    HTTPStatus.METHOD_NOT_ALLOWED,
                    {"error": "method_not_allowed", "message": "Use POST"},
                    extra_headers={"Allow": "POST"},
                )
                self._log_event("GET", path, HTTPStatus.METHOD_NOT_ALLOWED, "none", started, "method_not_allowed")
                return

            self._send_json(
                HTTPStatus.NOT_FOUND,
                {"error": "not_found", "message": "Endpoint not found"},
            )
            self._log_event("GET", path, HTTPStatus.NOT_FOUND, "none", started, "not_found")

        def do_POST(self) -> None:  # noqa: N802
            started = app.monotonic_fn()
            path = self._path_only()
            if path != "/v1/gemini/ephemeral-token":
                self._send_json(
                    HTTPStatus.NOT_FOUND,
                    {"error": "not_found", "message": "Endpoint not found"},
                )
                self._log_event("POST", path, HTTPStatus.NOT_FOUND, "none", started, "not_found")
                return

            device_id = app.devices.authenticate_authorization_header(
                self.headers.get("Authorization")
            )
            if device_id is None:
                self._send_json(
                    HTTPStatus.UNAUTHORIZED,
                    {
                        "error": "unauthorized",
                        "message": "Invalid or missing device bearer token",
                    },
                    extra_headers={"WWW-Authenticate": "Bearer"},
                )
                self._log_event("POST", path, HTTPStatus.UNAUTHORIZED, "unauthenticated", started, "auth_failed")
                return

            allowed, retry_after = app.rate_limiter.allow(device_id)
            if not allowed:
                self._send_json(
                    HTTPStatus.TOO_MANY_REQUESTS,
                    {
                        "error": "rate_limited",
                        "message": "Too many token requests for device",
                        "retryAfterSeconds": retry_after,
                    },
                    extra_headers={"Retry-After": str(retry_after)},
                )
                self._log_event("POST", path, HTTPStatus.TOO_MANY_REQUESTS, device_id, started, "rate_limited")
                return

            content_length_raw = self.headers.get("Content-Length", "0").strip()
            try:
                content_length = int(content_length_raw) if content_length_raw else 0
            except ValueError:
                self._send_json(
                    HTTPStatus.BAD_REQUEST,
                    {"error": "bad_request", "message": "Invalid Content-Length header"},
                )
                self._log_event("POST", path, HTTPStatus.BAD_REQUEST, device_id, started, "bad_content_length")
                return

            if content_length < 0:
                self._send_json(
                    HTTPStatus.BAD_REQUEST,
                    {"error": "bad_request", "message": "Invalid Content-Length header"},
                )
                self._log_event("POST", path, HTTPStatus.BAD_REQUEST, device_id, started, "bad_content_length")
                return

            if content_length > MAX_REQUEST_BODY_BYTES:
                self._send_json(
                    HTTPStatus.REQUEST_ENTITY_TOO_LARGE,
                    {"error": "payload_too_large", "message": "Request body too large"},
                )
                self._log_event(
                    "POST", path, HTTPStatus.REQUEST_ENTITY_TOO_LARGE, device_id, started, "payload_too_large"
                )
                return

            body: dict[str, Any] = {}
            if content_length > 0:
                raw_body = self.rfile.read(content_length)
                try:
                    parsed = json.loads(raw_body.decode("utf-8"))
                except (UnicodeDecodeError, json.JSONDecodeError):
                    self._send_json(
                        HTTPStatus.BAD_REQUEST,
                        {"error": "bad_request", "message": "Request body must be valid JSON"},
                    )
                    self._log_event("POST", path, HTTPStatus.BAD_REQUEST, device_id, started, "invalid_json")
                    return
                if not isinstance(parsed, dict):
                    self._send_json(
                        HTTPStatus.BAD_REQUEST,
                        {"error": "bad_request", "message": "Request body must be a JSON object"},
                    )
                    self._log_event("POST", path, HTTPStatus.BAD_REQUEST, device_id, started, "invalid_json_type")
                    return
                body = parsed

            try:
                result = app.issue_token(device_id, body)
            except ValueError as exc:
                self._send_json(
                    HTTPStatus.BAD_REQUEST,
                    {"error": "bad_request", "message": str(exc)},
                )
                self._log_event("POST", path, HTTPStatus.BAD_REQUEST, device_id, started, "invalid_options")
                return
            except UpstreamError as exc:
                self._send_json(
                    HTTPStatus.BAD_GATEWAY,
                    {
                        "error": "upstream_error",
                        "message": "Failed to mint ephemeral token from Gemini API",
                    },
                )
                self._log_event(
                    "POST",
                    path,
                    HTTPStatus.BAD_GATEWAY,
                    device_id,
                    started,
                    f"upstream_error status={exc.status_code}",
                )
                return

            self._send_json(HTTPStatus.OK, result)
            self._log_event("POST", path, HTTPStatus.OK, device_id, started, "issued")

        def _log_event(
            self,
            method: str,
            path: str,
            status: int,
            device_id: str,
            started: float,
            outcome: str,
        ) -> None:
            latency_ms = int((app.monotonic_fn() - started) * 1000)
            LOGGER.info(
                "method=%s path=%s status=%d device=%s outcome=%s latency_ms=%d",
                method,
                path,
                int(status),
                device_id,
                outcome,
                latency_ms,
            )

    return TokenIssuerHandler


def create_server(app: TokenIssuerApp) -> ThreadingHTTPServer:
    handler_cls = make_handler_class(app)
    return ThreadingHTTPServer((app.config.host, app.config.port), handler_cls)


def main() -> None:
    logging.basicConfig(
        level=os.environ.get("LOG_LEVEL", "INFO").upper(),
        format="%(asctime)s %(levelname)s %(name)s %(message)s",
    )
    config = IssuerConfig.from_env()
    app = TokenIssuerApp(config)
    server = create_server(app)
    LOGGER.info(
        "Qubito Gemini token issuer listening on http://%s:%d model=%s devices=%d",
        config.host,
        server.server_address[1],
        config.gemini_model,
        len(config.device_tokens),
    )
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        LOGGER.info("Shutting down Qubito Gemini token issuer")
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
