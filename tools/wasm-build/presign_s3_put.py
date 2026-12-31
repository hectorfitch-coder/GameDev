#!/usr/bin/env python3
"""Zero-dependency AWS S3 SigV4 presigned URL generator (GET/PUT).

Reads AWS_ACCESS_KEY_ID, AWS_SECRET_ACCESS_KEY, and optional AWS_SESSION_TOKEN
from the environment (e.g. via `aws configure export-credentials --format env`).
"""

import argparse
import datetime
import hashlib
import hmac
import os
import sys
import urllib.parse


def _sign(key: bytes, msg: str) -> bytes:
    return hmac.new(key, msg.encode("utf-8"), hashlib.sha256).digest()


def _signing_key(secret: str, datestamp: str, region: str, service: str) -> bytes:
    k_date = _sign(("AWS4" + secret).encode("utf-8"), datestamp)
    k_region = _sign(k_date, region)
    k_service = _sign(k_region, service)
    return _sign(k_service, "aws4_request")


def presign_s3_url(
    method: str,
    bucket: str,
    key: str,
    region: str,
    expires: int,
    access_key: str,
    secret_key: str,
    session_token: str | None = None,
) -> str:
    now = datetime.datetime.now(datetime.timezone.utc)
    amz_date = now.strftime("%Y%m%dT%H%M%SZ")
    datestamp = now.strftime("%Y%m%d")
    host = f"{bucket}.s3.{region}.amazonaws.com"
    service = "s3"
    credential_scope = f"{datestamp}/{region}/{service}/aws4_request"

    canonical_uri = "/" + urllib.parse.quote(key.lstrip("/"), safe="/-_.~")

    params = {
        "X-Amz-Algorithm": "AWS4-HMAC-SHA256",
        "X-Amz-Credential": f"{access_key}/{credential_scope}",
        "X-Amz-Date": amz_date,
        "X-Amz-Expires": str(expires),
        "X-Amz-SignedHeaders": "host",
    }
    if session_token:
        params["X-Amz-Security-Token"] = session_token

    canonical_querystring = "&".join(
        f"{urllib.parse.quote(k, safe='-_.~')}={urllib.parse.quote(v, safe='-_.~')}"
        for k, v in sorted(params.items())
    )
    canonical_headers = f"host:{host}\n"
    canonical_request = "\n".join(
        [
            method.upper(),
            canonical_uri,
            canonical_querystring,
            canonical_headers,
            "host",
            "UNSIGNED-PAYLOAD",
        ]
    )
    string_to_sign = "\n".join(
        [
            "AWS4-HMAC-SHA256",
            amz_date,
            credential_scope,
            hashlib.sha256(canonical_request.encode("utf-8")).hexdigest(),
        ]
    )
    key_bytes = _signing_key(secret_key, datestamp, region, service)
    signature = hmac.new(key_bytes, string_to_sign.encode("utf-8"), hashlib.sha256).hexdigest()

    return f"https://{host}{canonical_uri}?{canonical_querystring}&X-Amz-Signature={signature}"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--method", choices=["GET", "PUT"], required=True)
    parser.add_argument("--bucket", required=True)
    parser.add_argument("--key", required=True)
    parser.add_argument("--region", default="eu-west-2")
    parser.add_argument("--expires", type=int, default=21600)
    args = parser.parse_args()

    access_key = os.environ.get("AWS_ACCESS_KEY_ID", "").strip()
    secret_key = os.environ.get("AWS_SECRET_ACCESS_KEY", "").strip()
    session_token = os.environ.get("AWS_SESSION_TOKEN", "").strip() or None
    if not access_key or not secret_key:
        print("ERROR: AWS_ACCESS_KEY_ID / AWS_SECRET_ACCESS_KEY missing from env.", file=sys.stderr)
        return 1

    print(
        presign_s3_url(
            args.method,
            args.bucket,
            args.key,
            args.region,
            args.expires,
            access_key,
            secret_key,
            session_token,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
