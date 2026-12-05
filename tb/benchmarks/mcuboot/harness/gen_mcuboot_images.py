#!/usr/bin/env python3
"""Generate deterministic MCUboot signing/encryption keys and firmware fixtures.

Uses MCUboot's official scripts/imgtool.py to build signed, encrypted, and
security-counter-protected 16 KiB / 64 KiB images for all RV32 benchmark profiles.
"""

import base64
import hashlib
import sys
import types
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
MCUBOOT_SCRIPTS = HERE.parent / "mcuboot/scripts"

SLOT_SIZE = 81920
HEADER_SIZE = 0x200
ALIGN = 4
MAX_SECTORS = 32


def _ensure_imgtool():
    if "cbor2" not in sys.modules:
        try:
            import cbor2  # noqa: F401
        except ImportError:
            def _missing_cbor2(*_args, **_kwargs):
                raise RuntimeError("cbor2 is required only for --boot-record")
            sys.modules["cbor2"] = types.SimpleNamespace(dumps=_missing_cbor2)
    if str(MCUBOOT_SCRIPTS) not in sys.path:
        sys.path.insert(0, str(MCUBOOT_SCRIPTS))
    from imgtool import main as imgtool_main
    return imgtool_main


def _run_imgtool(cmd_func, args):
    cmd_func.main(args=list(map(str, args)), standalone_mode=False)


def _deterministic_payload(seed: str, size: int) -> bytes:
    out = bytearray()
    counter = 0
    while len(out) < size:
        h = hashlib.sha256(f"{seed}:{counter}".encode()).digest()
        out.extend(h)
        counter += 1
    return bytes(out[:size])


def _format_c_array(name: str, data: bytes, const_len: bool = False) -> str:
    lines = [f"static const uint8_t {name}[] __attribute__((aligned(4))) = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in data[i:i + 16])
        lines.append(f"    {chunk},")
    lines.append("};")
    if const_len:
        lines.append(f"static const unsigned int {name}_len = {len(data)}U;")
    else:
        lines.append(f"#define {name.upper()}_LEN {len(data)}U")
    return "\n".join(lines) + "\n"


def _split_padded_image(data: bytes) -> tuple[bytes, bytes]:
    """Split an 80 KiB padded slot image into (head, tail) omitting middle 0xFF."""
    if len(data) != SLOT_SIZE:
        return data, b""
    trailer_zone_start = SLOT_SIZE - 4096
    head_end = trailer_zone_start
    while head_end > 0 and data[head_end - 1] == 0xFF:
        head_end -= 1
    tail_start = trailer_zone_start
    while tail_start < SLOT_SIZE and data[tail_start] == 0xFF:
        tail_start += 1
    tail = data[tail_start:] if tail_start < SLOT_SIZE else b""
    return data[:head_end], tail


def _format_sim_image(name: str, data: bytes) -> str:
    head, tail = _split_padded_image(data)
    out = []
    out.append(_format_c_array(f"{name}_head", head))
    if tail:
        out.append(_format_c_array(f"{name}_tail", tail))
        tail_ref = f"{name}_tail"
        tail_len = f"{len(tail)}U"
    else:
        tail_ref = "NULL"
        tail_len = "0U"
    out.append(
        f"static const mcuboot_sim_image_t {name} = {{\n"
        f"    .head = {name}_head,\n"
        f"    .head_len = {len(head)}U,\n"
        f"    .tail = {tail_ref},\n"
        f"    .tail_len = {tail_len},\n"
        f"}};\n"
    )
    return "\n".join(out)


def _export_pub_der(pem_path: Path) -> bytes:
    from imgtool import keys
    return keys.load(str(pem_path)).get_public_bytes()


def _export_priv_der(pem_path: Path) -> bytes:
    from cryptography.hazmat.primitives import serialization
    key = serialization.load_pem_private_key(pem_path.read_bytes(), password=None)
    return key.private_bytes(
        encoding=serialization.Encoding.DER,
        format=serialization.PrivateFormat.PKCS8,
        encryption_algorithm=serialization.NoEncryption(),
    )


def _export_pub_pem(pem_path: Path, out_pub_pem: Path) -> None:
    from cryptography.hazmat.primitives import serialization
    key = serialization.load_pem_private_key(pem_path.read_bytes(), password=None)
    pub_pem = key.public_key().public_bytes(
        encoding=serialization.Encoding.PEM,
        format=serialization.PublicFormat.SubjectPublicKeyInfo,
    )
    out_pub_pem.write_bytes(pub_pem)


def _inputs_digest() -> str:
    h = hashlib.sha256()
    for p in (Path(__file__).resolve(), MCUBOOT_SCRIPTS / "imgtool/main.py"):
        if p.is_file():
            h.update(p.read_bytes())
    return h.hexdigest()


def generate_all(out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    stamp = out_dir / ".fixtures_v2.stamp"
    digest = _inputs_digest()
    expected_headers = [
        out_dir / "mcuboot_keys.h",
        out_dir / "mcuboot_fixtures_rsa2048_swap.h",
        out_dir / "mcuboot_fixtures_rsa2048_overwrite.h",
        out_dir / "mcuboot_fixtures_ec384_kw256.h",
        out_dir / "mcuboot_fixtures_ec256_ecies.h",
    ]
    if (
        stamp.is_file()
        and stamp.read_text().strip() == digest
        and all(h.is_file() for h in expected_headers)
    ):
        return

    imgtool = _ensure_imgtool()
    work = out_dir / "work"
    work.mkdir(parents=True, exist_ok=True)

    # 1. Generate signing keys (ECDSA-P256, ECDSA-P384, RSA-2048) and encryption keys
    ec256_key = work / "sign_ec256.pem"
    ec384_key = work / "sign_ec384.pem"
    rsa2048_key = work / "sign_rsa2048.pem"
    ecies_priv_pem = work / "enc_ec256_priv.pem"
    ecies_pub_pem = work / "enc_ec256_pub.pem"

    for key_path, key_type in [
        (ec256_key, "ecdsa-p256"),
        (ec384_key, "ecdsa-p384"),
        (rsa2048_key, "rsa-2048"),
        (ecies_priv_pem, "ecdsa-p256"),
    ]:
        if not key_path.is_file():
            _run_imgtool(imgtool.keygen, ["-k", key_path, "-t", key_type])

    _export_pub_pem(ecies_priv_pem, ecies_pub_pem)

    # Fixed AES-KW KEKs (128-bit and 256-bit), saved as base64 for imgtool -E
    kw128_raw = bytes(range(0x10, 0x20))
    kw256_raw = bytes(range(0x20, 0x40))
    kw128_b64 = work / "enc_kw128.b64"
    kw256_b64 = work / "enc_kw256.b64"
    kw128_b64.write_text(base64.b64encode(kw128_raw).decode() + "\n")
    kw256_b64.write_text(base64.b64encode(kw256_raw).decode() + "\n")

    # Write mcuboot_keys.h
    keys_h = [
        "#ifndef MCUBOOT_KEYS_H",
        "#define MCUBOOT_KEYS_H",
        "#include <stdint.h>",
        "",
        _format_c_array("mcuboot_ec256_pub_der", _export_pub_der(ec256_key), const_len=True),
        _format_c_array("mcuboot_ec384_pub_der", _export_pub_der(ec384_key), const_len=True),
        _format_c_array("mcuboot_rsa2048_pub_der", _export_pub_der(rsa2048_key), const_len=True),
        _format_c_array("mcuboot_enc_kw128_key", kw128_raw, const_len=True),
        _format_c_array("mcuboot_enc_kw256_key", kw256_raw, const_len=True),
        _format_c_array("mcuboot_enc_ec256_priv_der", _export_priv_der(ecies_priv_pem), const_len=True),
        "#endif /* MCUBOOT_KEYS_H */",
        "",
    ]
    (out_dir / "mcuboot_keys.h").write_text("\n".join(keys_h))

    # 2. Raw deterministic firmware payloads (v1 and v2, 16 KiB and 64 KiB)
    payloads = {
        "v1_16k": _deterministic_payload("mcuboot-fw-v1-16k", 16384),
        "v2_16k": _deterministic_payload("mcuboot-fw-v2-16k", 16384),
        "v1_64k": _deterministic_payload("mcuboot-fw-v1-64k", 65536),
        "v2_64k": _deterministic_payload("mcuboot-fw-v2-64k", 65536),
    }
    payload_paths = {}
    for k, data in payloads.items():
        p = work / f"payload_{k}.bin"
        p.write_bytes(data)
        payload_paths[k] = p

    def sign_img(in_key: str, out_name: str, key_file: Path, version: str,
                 extra_args: list) -> bytes:
        out_path = work / f"{out_name}.bin"
        args = [
            "-k", key_file,
            "--header-size", str(HEADER_SIZE),
            "--pad-header",
            "--align", str(ALIGN),
            "--slot-size", str(SLOT_SIZE),
            "--max-sectors", str(MAX_SECTORS),
            "-v", version,
        ] + extra_args + [payload_paths[in_key], out_path]
        _run_imgtool(imgtool.sign, args)
        return out_path.read_bytes()

    # ------------------------------------------------------------------
    # Profile 1: RSA-2048 + SHA-256 + AES-128-CTR (AES-KW) + Swap-Move + HW Rollback
    # ------------------------------------------------------------------
    p1_v1_clear_16k = sign_img(
        "v1_16k", "p1_rsa_v1_clear_16k", rsa2048_key, "1.0.0",
        ["-s", "2", "--confirm", "-c", "-E", kw128_b64],
    )
    p1_v2_enc_16k = sign_img(
        "v2_16k", "p1_rsa_v2_enc_16k", rsa2048_key, "2.0.0",
        ["-s", "3", "--pad", "-E", kw128_b64],
    )
    p1_downgrade_16k = sign_img(
        "v2_16k", "p1_rsa_downgrade_16k", rsa2048_key, "1.5.0",
        ["-s", "1", "--pad", "-E", kw128_b64],
    )
    p1_v1_clear_64k = sign_img(
        "v1_64k", "p1_rsa_v1_clear_64k", rsa2048_key, "1.0.0",
        ["-s", "2", "--confirm", "-c", "-E", kw128_b64],
    )
    p1_v2_enc_64k = sign_img(
        "v2_64k", "p1_rsa_v2_enc_64k", rsa2048_key, "2.0.0",
        ["-s", "3", "--pad", "-E", kw128_b64],
    )

    p1_h = [
        "#ifndef MCUBOOT_FIXTURES_RSA2048_SWAP_H",
        "#define MCUBOOT_FIXTURES_RSA2048_SWAP_H",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "#include \"mcuboot_harness.h\"",
        "",
        _format_c_array("mcuboot_payload_v1_16k", payloads["v1_16k"]),
        _format_c_array("mcuboot_payload_v2_16k", payloads["v2_16k"]),
        _format_c_array("mcuboot_payload_v2_64k", payloads["v2_64k"]),
        _format_sim_image("mcuboot_rsa_v1_clear_16k", p1_v1_clear_16k),
        _format_sim_image("mcuboot_rsa_v2_enc_16k", p1_v2_enc_16k),
        _format_sim_image("mcuboot_rsa_downgrade_enc_16k", p1_downgrade_16k),
        _format_sim_image("mcuboot_rsa_v1_clear_64k", p1_v1_clear_64k),
        _format_sim_image("mcuboot_rsa_v2_enc_64k", p1_v2_enc_64k),
        "#endif /* MCUBOOT_FIXTURES_RSA2048_SWAP_H */",
        "",
    ]
    (out_dir / "mcuboot_fixtures_rsa2048_swap.h").write_text("\n".join(p1_h))

    # ------------------------------------------------------------------
    # Profile 2: RSA-2048 + SHA-256 + AES-128-CTR (AES-KW) + Overwrite-Only
    # ------------------------------------------------------------------
    p2_v1_plain_16k = sign_img(
        "v1_16k", "p2_v1_plain_16k", rsa2048_key, "1.0.0",
        ["--overwrite-only", "--confirm"],
    )
    p2_v2_enc_16k = sign_img(
        "v2_16k", "p2_v2_enc_16k", rsa2048_key, "2.0.0",
        ["--overwrite-only", "--pad", "-E", kw128_b64],
    )
    p2_v1_plain_64k = sign_img(
        "v1_64k", "p2_v1_plain_64k", rsa2048_key, "1.0.0",
        ["--overwrite-only", "--confirm"],
    )
    p2_v2_enc_64k = sign_img(
        "v2_64k", "p2_v2_enc_64k", rsa2048_key, "2.0.0",
        ["--overwrite-only", "--pad", "-E", kw128_b64],
    )

    p2_h = [
        "#ifndef MCUBOOT_FIXTURES_RSA2048_OVERWRITE_H",
        "#define MCUBOOT_FIXTURES_RSA2048_OVERWRITE_H",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "#include \"mcuboot_harness.h\"",
        "",
        _format_c_array("mcuboot_payload_v2_16k", payloads["v2_16k"]),
        _format_c_array("mcuboot_payload_v2_64k", payloads["v2_64k"]),
        _format_sim_image("mcuboot_rsa_ow_v1_plain_16k", p2_v1_plain_16k),
        _format_sim_image("mcuboot_rsa_ow_v2_enc_16k", p2_v2_enc_16k),
        _format_sim_image("mcuboot_rsa_ow_v1_plain_64k", p2_v1_plain_64k),
        _format_sim_image("mcuboot_rsa_ow_v2_enc_64k", p2_v2_enc_64k),
        "#endif /* MCUBOOT_FIXTURES_RSA2048_OVERWRITE_H */",
        "",
    ]
    (out_dir / "mcuboot_fixtures_rsa2048_overwrite.h").write_text("\n".join(p2_h))

    # ------------------------------------------------------------------
    # Profile 3: ECDSA-P384 + SHA-384 + AES-256-CTR (AES-KW-256) + Swap-Move
    # ------------------------------------------------------------------
    p3_v1_clear_16k = sign_img(
        "v1_16k", "p3_v1_clear_16k", ec384_key, "1.0.0",
        ["--sha", "384", "--confirm", "-c", "-E", kw256_b64, "--encrypt-keylen", "256"],
    )
    p3_v2_enc_16k = sign_img(
        "v2_16k", "p3_v2_enc_16k", ec384_key, "2.0.0",
        ["--sha", "384", "--pad", "-E", kw256_b64, "--encrypt-keylen", "256"],
    )
    p3_v1_clear_64k = sign_img(
        "v1_64k", "p3_v1_clear_64k", ec384_key, "1.0.0",
        ["--sha", "384", "--confirm", "-c", "-E", kw256_b64, "--encrypt-keylen", "256"],
    )
    p3_v2_enc_64k = sign_img(
        "v2_64k", "p3_v2_enc_64k", ec384_key, "2.0.0",
        ["--sha", "384", "--pad", "-E", kw256_b64, "--encrypt-keylen", "256"],
    )

    p3_h = [
        "#ifndef MCUBOOT_FIXTURES_EC384_KW256_H",
        "#define MCUBOOT_FIXTURES_EC384_KW256_H",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "#include \"mcuboot_harness.h\"",
        "",
        _format_c_array("mcuboot_payload_v2_16k", payloads["v2_16k"]),
        _format_c_array("mcuboot_payload_v2_64k", payloads["v2_64k"]),
        _format_sim_image("mcuboot_ec384_v1_clear_16k", p3_v1_clear_16k),
        _format_sim_image("mcuboot_ec384_v2_enc_16k", p3_v2_enc_16k),
        _format_sim_image("mcuboot_ec384_v1_clear_64k", p3_v1_clear_64k),
        _format_sim_image("mcuboot_ec384_v2_enc_64k", p3_v2_enc_64k),
        "#endif /* MCUBOOT_FIXTURES_EC384_KW256_H */",
        "",
    ]
    (out_dir / "mcuboot_fixtures_ec384_kw256.h").write_text("\n".join(p3_h))

    # ------------------------------------------------------------------
    # Profile 4: ECDSA-P256 + SHA-256 + AES-256-CTR (ECIES-P256) + Swap-Move
    # ------------------------------------------------------------------
    p4_v1_clear_16k = sign_img(
        "v1_16k", "p4_v1_clear_16k", ec256_key, "1.0.0",
        ["--confirm", "-c", "-E", ecies_pub_pem, "--encrypt-keylen", "256"],
    )
    p4_v2_enc_16k = sign_img(
        "v2_16k", "p4_v2_enc_16k", ec256_key, "2.0.0",
        ["--pad", "-E", ecies_pub_pem, "--encrypt-keylen", "256"],
    )
    p4_v1_clear_64k = sign_img(
        "v1_64k", "p4_v1_clear_64k", ec256_key, "1.0.0",
        ["--confirm", "-c", "-E", ecies_pub_pem, "--encrypt-keylen", "256"],
    )
    p4_v2_enc_64k = sign_img(
        "v2_64k", "p4_v2_enc_64k", ec256_key, "2.0.0",
        ["--pad", "-E", ecies_pub_pem, "--encrypt-keylen", "256"],
    )

    p4_h = [
        "#ifndef MCUBOOT_FIXTURES_EC256_ECIES_H",
        "#define MCUBOOT_FIXTURES_EC256_ECIES_H",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "#include \"mcuboot_harness.h\"",
        "",
        _format_c_array("mcuboot_payload_v2_16k", payloads["v2_16k"]),
        _format_c_array("mcuboot_payload_v2_64k", payloads["v2_64k"]),
        _format_sim_image("mcuboot_ecies_v1_clear_16k", p4_v1_clear_16k),
        _format_sim_image("mcuboot_ecies_v2_enc_16k", p4_v2_enc_16k),
        _format_sim_image("mcuboot_ecies_v1_clear_64k", p4_v1_clear_64k),
        _format_sim_image("mcuboot_ecies_v2_enc_64k", p4_v2_enc_64k),
        "#endif /* MCUBOOT_FIXTURES_EC256_ECIES_H */",
        "",
    ]
    (out_dir / "mcuboot_fixtures_ec256_ecies.h").write_text("\n".join(p4_h))

    stamp.write_text(digest + "\n")


if __name__ == "__main__":
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/benchmarks/mcuboot/gen"
    generate_all(target)
    print(f"Generated MCUboot fixtures in {target}")
