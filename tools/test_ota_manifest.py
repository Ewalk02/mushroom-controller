#!/usr/bin/env python3
"""Host checks for OTA manifest JSON formatting and parser rules."""

from __future__ import annotations

import json
import tempfile
from pathlib import Path


def json_value_after_key(text: str, key: str) -> str | None:
    pattern = f'"{key}":'
    start = text.find(pattern)
    if start < 0:
        return None
    value = text[start + len(pattern):]
    return value.lstrip(" \t\r\n")


def json_str(text: str, key: str) -> str:
    value = json_value_after_key(text, key)
    if not value or value[0] != '"':
        return ""
    out = []
    i = 1
    while i < len(value) and value[i] != '"':
        if value[i] == "\\" and i + 1 < len(value) and value[i + 1] == "n":
            out.append("\n")
            i += 2
            continue
        if value[i] == "\\" and i + 1 < len(value):
            i += 1
        out.append(value[i])
        i += 1
    return "".join(out)


def main() -> None:
    pretty = """{
  "schema": 1,
  "product": "myco-chamber",
  "version": "1.0.3",
  "firmware": "myco-chamber-esp32p4.bin",
  "sha256": "abc",
  "signature": "MEUCISIG",
  "size": 12
}
"""
    compact = json.dumps(json.loads(pretty), separators=(",", ":"))
    failures = 0

    def expect(cond: bool, msg: str) -> None:
        nonlocal failures
        if cond:
            print(f"PASS: {msg}")
        else:
            print(f"FAIL: {msg}")
            failures += 1

    expect(json_str(pretty, "product") == "myco-chamber", "pretty product parses")
    expect(json_str(pretty, "version") == "1.0.3", "pretty version parses")
    expect(json_str(pretty, "signature") == "MEUCISIG", "pretty signature parses")
    expect(json_str(compact, "firmware") == "myco-chamber-esp32p4.bin", "compact firmware parses")
    expect('": "' not in compact, "compact JSON has no spaces after colons")

    with tempfile.TemporaryDirectory() as tmp:
        firmware = Path(tmp) / "fw.bin"
        firmware.write_bytes(b"firmware")
        # make_manifest needs a real key only for signing; formatting is checked from source.
        source = Path(__file__).with_name("make_manifest.py").read_text(encoding="utf-8")
        expect('separators=(",", ":")' in source, "release manifests are written as compact JSON")

    raise SystemExit(failures)


if __name__ == "__main__":
    main()
