"""Manifest rules shared by Android packaging and the SDK signing tool."""

import re

ABI = 8


def valid_plugin_id(key):
    return key not in ("auto", "direct") and re.fullmatch(r"[a-z][a-z0-9_-]{0,59}", key) is not None


def is_arm64_module(header):
    # Little-endian ELF64, ET_DYN, EM_AARCH64.
    return header[:6] == b"\x7fELF\x02\x01" and header[16:20] == b"\x03\x00\xb7\x00"


def parse_manifest(text):
    fields = {}
    for line in text.splitlines():
        if not line:
            continue
        name, sep, value = line.partition("=")
        if not sep or not name or name != name.strip() or name in fields or name == "path":
            raise ValueError(f"Invalid or duplicate ocha.ini field {name!r}")
        fields[name] = value
    key = fields.get("id", "")
    if (
        not valid_plugin_id(key)
        or fields.get("abi") != str(ABI)
        or fields.get("kind") not in ("engine", "plugin")
        or fields.get("entry") != key + ".so"
        or not fields.get("name", "").strip()
        or not fields.get("version", "").strip()
    ):
        raise ValueError(f"Invalid plugin identity or entry for {key!r}")
    return fields
