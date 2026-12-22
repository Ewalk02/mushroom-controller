#!/usr/bin/env python3
"""Create a signed Myco Chamber OTA manifest.

The private key must stay outside the repository. Example:

  python3 tools/make_manifest.py \\
      --bin build/mushroom_chamber_hwtest.bin \\
      --key ~/.myco-chamber/ota_signing_key.pem \\
      --version 1.0.1 \\
      --notes "Improved humidity regulation"
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import subprocess
from pathlib import Path


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def canonical(fields: dict[str, str]) -> bytes:
    lines = [
        "MYCO-OTA-1",
        f"product={fields['product']}",
        f"hardware={fields['hardware']}",
        f"channel={fields['channel']}",
        f"version={fields['version']}",
        f"build_id={fields['build_id']}",
        f"build_date={fields['build_date']}",
        f"git_commit={fields['git_commit']}",
        f"firmware_schema={fields['firmware_schema']}",
        f"min_upgrade_from={fields['min_upgrade_from']}",
        f"partition_schema={fields['partition_schema']}",
        f"firmware={fields['firmware']}",
        f"size={fields['size']}",
        f"sha256={fields['sha256']}",
        f"notes_sha256={fields['notes_sha256']}",
        "",
    ]
    return "\n".join(lines).encode("utf-8")


def sign(payload: bytes, key_path: Path) -> str:
    proc = subprocess.run(
        ["openssl", "dgst", "-sha256", "-sign", str(key_path)],
        input=payload,
        check=True,
        capture_output=True,
    )
    return base64.b64encode(proc.stdout).decode("ascii")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", required=True)
    parser.add_argument("--key", required=True)
    parser.add_argument("--out", default="manifest.json")
    parser.add_argument("--version", required=True)
    parser.add_argument("--build-id", default="")
    parser.add_argument("--build-date", default="")
    parser.add_argument("--git-commit", default="")
    parser.add_argument("--notes", default="")
    parser.add_argument("--min-upgrade-from", default="1.0.0")
    args = parser.parse_args()

    firmware = Path(args.bin).read_bytes()
    notes = args.notes.replace("\r\n", "\n")
    fields = {
        "product": "myco-chamber",
        "hardware": "waveshare-esp32-p4-wifi6",
        "channel": "stable",
        "version": args.version.lstrip("v"),
        "build_id": args.build_id or args.version,
        "build_date": args.build_date,
        "git_commit": args.git_commit,
        "firmware_schema": "1",
        "min_upgrade_from": args.min_upgrade_from,
        "partition_schema": "2",
        "firmware": "myco-chamber-esp32p4.bin",
        "size": str(len(firmware)),
        "sha256": sha256_hex(firmware),
        "notes_sha256": sha256_hex(notes.encode("utf-8")),
    }
    signature = sign(canonical(fields), Path(args.key))
    manifest = {
        "schema": 1,
        "product": fields["product"],
        "hardware": fields["hardware"],
        "channel": fields["channel"],
        "version": fields["version"],
        "build_id": fields["build_id"],
        "build_date": fields["build_date"],
        "git_commit": fields["git_commit"],
        "firmware_schema": 1,
        "min_upgrade_from": fields["min_upgrade_from"],
        "partition_schema": 2,
        "firmware": fields["firmware"],
        "size": int(fields["size"]),
        "sha256": fields["sha256"],
        "notes": notes,
        "notes_sha256": fields["notes_sha256"],
        "sig_alg": "ecdsa-p256-sha256",
        "signature": signature,
    }
    # Compact JSON keeps older controllers able to parse the signed manifest.
    Path(args.out).write_text(json.dumps(manifest, separators=(",", ":")) + "\n", encoding="utf-8")
    print(f"Wrote {args.out}")


if __name__ == "__main__":
    main()
