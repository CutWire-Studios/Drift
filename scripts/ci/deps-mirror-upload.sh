#!/usr/bin/env bash
# Uploads every file in a directory to the dependency mirror (deps.cutwire.org), named by its
# SHA512: the name vcpkg's x-azurl asset source and the Flatpak manifests' mirror-urls ask for.
# Run by deps-mirror.yml on vcpkg's downloads directory after a build that fetched from the
# original URLs, and on the directory scripts/ci/mirror-sources.py fetch fills.
#
# An object that is already there is skipped, because its name is the hash of its contents. Files
# that are not vcpkg assets (git archives from vcpkg_from_git) are uploaded too; nothing asks for
# them, so they only cost storage.
#
# Needs R2_ENDPOINT, R2_BUCKET, R2_ACCESS_KEY_ID and R2_SECRET_ACCESS_KEY in the environment.
set -euo pipefail

dir=${1:?usage: deps-mirror-upload.sh <dir>}
: "${R2_ENDPOINT:?}" "${R2_BUCKET:?}" "${R2_ACCESS_KEY_ID:?}" "${R2_SECRET_ACCESS_KEY:?}"

# Signed in Python rather than `curl --aws-sigv4`: Ubuntu 22.04 ships curl 7.81, whose SigV4
# implementation omits x-amz-content-sha256, which Cloudflare R2 rejects with HTTP 400.
exec python3 - "$dir" <<'PY'
import datetime
import hashlib
import hmac
import http.client
import os
import pathlib
import sys
import time
import urllib.parse

EMPTY_SHA256 = hashlib.sha256(b"").hexdigest()
REGION = "auto"
SERVICE = "s3"

endpoint = os.environ["R2_ENDPOINT"].rstrip("/")
bucket = os.environ["R2_BUCKET"]
access_key = os.environ["R2_ACCESS_KEY_ID"]
secret_key = os.environ["R2_SECRET_ACCESS_KEY"]
parsed = urllib.parse.urlsplit(endpoint)
scheme = parsed.scheme
host = parsed.netloc
base_path = parsed.path.rstrip("/")


def sign(key: bytes, msg: str) -> bytes:
    return hmac.new(key, msg.encode("utf-8"), hashlib.sha256).digest()


def sigv4_headers(method: str, uri_path: str, payload_sha256: str) -> dict[str, str]:
    now = datetime.datetime.now(datetime.timezone.utc)
    amz_date = now.strftime("%Y%m%dT%H%M%SZ")
    date_stamp = now.strftime("%Y%m%d")
    canonical_headers = (
        f"host:{host}\n"
        f"x-amz-content-sha256:{payload_sha256}\n"
        f"x-amz-date:{amz_date}\n"
    )
    signed_headers = "host;x-amz-content-sha256;x-amz-date"
    canonical_request = "\n".join([
        method,
        uri_path,
        "",
        canonical_headers,
        signed_headers,
        payload_sha256,
    ])
    scope = f"{date_stamp}/{REGION}/{SERVICE}/aws4_request"
    string_to_sign = "\n".join([
        "AWS4-HMAC-SHA256",
        amz_date,
        scope,
        hashlib.sha256(canonical_request.encode("utf-8")).hexdigest(),
    ])
    k_date = sign(("AWS4" + secret_key).encode("utf-8"), date_stamp)
    k_region = sign(k_date, REGION)
    k_service = sign(k_region, SERVICE)
    k_signing = sign(k_service, "aws4_request")
    signature = hmac.new(k_signing, string_to_sign.encode("utf-8"), hashlib.sha256).hexdigest()
    return {
        "Host": host,
        "x-amz-date": amz_date,
        "x-amz-content-sha256": payload_sha256,
        "Authorization": (
            f"AWS4-HMAC-SHA256 Credential={access_key}/{scope}, "
            f"SignedHeaders={signed_headers}, Signature={signature}"
        ),
    }


def request(method: str, uri_path: str, payload_sha256: str, file_path: pathlib.Path | None = None) -> tuple[int, bytes]:
    last_err: Exception | None = None
    for attempt in range(4):
        conn = (
            http.client.HTTPSConnection(host, timeout=120)
            if scheme == "https"
            else http.client.HTTPConnection(host, timeout=120)
        )
        try:
            headers = sigv4_headers(method, uri_path, payload_sha256)
            if file_path is not None:
                headers["Content-Length"] = str(file_path.stat().st_size)
                with file_path.open("rb") as fh:
                    conn.request(method, uri_path, body=fh, headers=headers)
                    resp = conn.getresponse()
                    body = resp.read()
            else:
                conn.request(method, uri_path, headers=headers)
                resp = conn.getresponse()
                body = resp.read()
            if resp.status < 500 or attempt == 3:
                return resp.status, body
            last_err = RuntimeError(f"HTTP {resp.status}: {body.decode('utf-8', 'replace')}")
        except (OSError, http.client.HTTPException) as err:
            last_err = err
            if attempt == 3:
                raise
        finally:
            conn.close()
        time.sleep(2 ** attempt)
    raise last_err  # unreachable


def hash_file(path: pathlib.Path) -> tuple[str, str]:
    h512 = hashlib.sha512()
    h256 = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(1024 * 1024):
            h512.update(chunk)
            h256.update(chunk)
    return h512.hexdigest(), h256.hexdigest()


root = pathlib.Path(sys.argv[1])
uploaded = 0
present = 0
for entry in sorted(root.iterdir()):
    if not entry.is_file():
        continue
    sha512, sha256 = hash_file(entry)
    uri_path = f"{base_path}/{bucket}/{sha512}"
    status, body = request("HEAD", uri_path, EMPTY_SHA256)
    if status == 200:
        present += 1
        continue
    if status != 404:
        sys.stderr.write(f"HEAD {uri_path} failed with HTTP {status}: {body.decode('utf-8', 'replace')}\n")
        sys.exit(1)
    status, body = request("PUT", uri_path, sha256, entry)
    if status not in (200, 201, 204):
        sys.stderr.write(f"PUT {uri_path} ({entry.name}) failed with HTTP {status}: {body.decode('utf-8', 'replace')}\n")
        sys.exit(1)
    print(f"uploaded {entry.name} as {sha512}", flush=True)
    uploaded += 1

print(f"{uploaded} uploaded, {present} already in the mirror")
PY
