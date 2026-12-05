#!/usr/bin/env python3
"""Host-side wolfBoot firmware fixture generator.

Compiles wolfBoot's official `keygen` and `sign` host tools under
build/benchmarks/wolfboot/host_tools/ (using the existing wolfSSL submodule
without writing any files inside either submodule), generates deterministic
16 KiB and 64 KiB test firmware images, signs and encrypts them, and emits C
fixture headers under build/benchmarks/wolfboot/gen/.
"""

import hashlib
import os
import re
import subprocess
import sys
import threading
from pathlib import Path

HERE = Path(__file__).resolve().parent
WOLFBOOT_DIR = HERE.parent
ROOT = WOLFBOOT_DIR.parents[2]
WOLFBOOT = WOLFBOOT_DIR / "wolfboot"
WOLFSSL = ROOT / "tb/benchmarks/wolfssl/wolfssl"
BUILD = ROOT / "build/benchmarks/wolfboot"
HOST_TOOLS = BUILD / "host_tools"
GEN_DIR = BUILD / "gen"

KEYTOOLS_DIR = WOLFBOOT / "tools/keytools"

HOST_WOLFCRYPT_SRCS = [
    "asn.c", "aes.c", "ecc.c", "coding.c", "chacha.c",
    "ed25519.c", "ed448.c", "fe_operations.c", "ge_operations.c",
    "fe_448.c", "ge_448.c", "hash.c", "logging.c", "memory.c",
    "random.c", "rsa.c", "sp_int.c", "sp_c32.c", "sp_c64.c",
    "sha3.c", "sha256.c", "sha512.c", "tfm.c", "wc_port.c",
    "wolfmath.c", "wc_lms.c", "wc_lms_impl.c",
    "wc_xmss.c", "wc_xmss_impl.c", "wc_mldsa.c",
]

# Fixed symmetric keys & nonces (non-zero, non-0xFF so encrypt_key_is_valid passes)
AES128_KEY   = bytes(range(0x10, 0x20))           # 16 bytes
AES128_NONCE = bytes(range(0xA0, 0xB0))           # 16 bytes
AES256_KEY   = bytes(range(0x20, 0x40))           # 32 bytes
AES256_NONCE = bytes(range(0xB0, 0xC0))           # 16 bytes
CHACHA_KEY   = bytes(range(0x30, 0x50))           # 32 bytes
CHACHA_NONCE = bytes(range(0xC0, 0xCC))           # 12 bytes


def run(cmd, cwd=ROOT):
    res = subprocess.run(
        list(map(str, cmd)), cwd=cwd, text=True,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180,
    )
    if res.returncode != 0:
        raise RuntimeError(f"Command failed ({res.returncode}): {' '.join(map(str, cmd))}\n{res.stdout}")
    return res.stdout


def build_host_tools():
    HOST_TOOLS.mkdir(parents=True, exist_ok=True)
    obj_dir = HOST_TOOLS / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)

    keygen_bin = HOST_TOOLS / "keygen"
    sign_bin = HOST_TOOLS / "sign"
    if keygen_bin.is_file() and sign_bin.is_file():
        return keygen_bin, sign_bin

    cc = os.getenv("HOST_CC", "gcc")
    cflags = [
        "-O2", "-DWOLFSSL_USER_SETTINGS", "-DDELTA_UPDATES",
        "-DML_DSA_LEVEL=2", "-DLMS_LEVELS=1", "-DLMS_HEIGHT=10",
        "-DLMS_WINTERNITZ=8", "-DWOLFBOOT_XMSS_PARAMS=\"XMSS-SHA2_10_256\"",
        "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-parameter",
        f"-I{KEYTOOLS_DIR}",
        f"-I{WOLFBOOT / 'include'}",
        f"-I{WOLFSSL}",
    ]

    common_srcs = [WOLFBOOT / "src/delta.c"] + [
        WOLFSSL / "wolfcrypt/src" / name for name in HOST_WOLFCRYPT_SRCS
    ]
    tool_srcs = [KEYTOOLS_DIR / "keygen.c", KEYTOOLS_DIR / "sign.c"]

    tasks = []
    common_objs = []
    for src in common_srcs:
        obj = obj_dir / (src.stem + ".o")
        common_objs.append(obj)
        if not obj.is_file() or obj.stat().st_mtime < src.stat().st_mtime:
            tasks.append(([cc, *cflags, "-c", src, "-o", obj], obj))

    tool_objs = {}
    for src in tool_srcs:
        obj = obj_dir / (src.stem + ".o")
        tool_objs[src.stem] = obj
        if not obj.is_file() or obj.stat().st_mtime < src.stat().st_mtime:
            tasks.append(([cc, *cflags, "-c", src, "-o", obj], obj))

    if tasks:
        errors = []
        sem = threading.Semaphore(max(1, os.cpu_count() or 4))

        def worker(cmd):
            with sem:
                res = subprocess.run(
                    list(map(str, cmd)), cwd=ROOT, text=True,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120,
                )
                if res.returncode != 0:
                    errors.append(res.stdout)

        threads = [threading.Thread(target=worker, args=(cmd,)) for cmd, _ in tasks]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        if errors:
            raise RuntimeError(f"Host tool build failed:\n{errors[0]}")

    run([cc, tool_objs["keygen"], *common_objs, "-o", keygen_bin])
    run([cc, tool_objs["sign"], *common_objs, "-o", sign_bin])
    return keygen_bin, sign_bin


def extract_pubkey_from_keystore(keystore_c_path):
    text = keystore_c_path.read_text()
    m = re.search(r"\.pubkey\s*=\s*\{([^}]+)\}", text, re.S)
    if not m:
        raise RuntimeError(f"Could not parse pubkey from {keystore_c_path}")
    hex_bytes = re.findall(r"0x([0-9a-fA-F]{2})", m.group(1))
    return bytes(int(b, 16) for b in hex_bytes)


def make_payload(size, seed):
    state = seed & 0xFFFFFFFF
    out = bytearray(size)
    for i in range(size):
        state ^= (state << 13) & 0xFFFFFFFF
        state ^= (state >> 17) & 0xFFFFFFFF
        state ^= (state << 5) & 0xFFFFFFFF
        out[i] = state & 0xFF
    return bytes(out)


def fmt_c_array(name, data):
    lines = [f"static const uint8_t {name}[{len(data)}] __attribute__((aligned(4))) = {{"]
    for off in range(0, len(data), 16):
        chunk = data[off:off + 16]
        lines.append("    " + ", ".join(f"0x{b:02X}U" for b in chunk) + ",")
    lines.append("};")
    lines.append(f"#define {name.upper()}_LEN {len(data)}U")
    return "\n".join(lines)


def write_profile_header(path, guard, arrays):
    body = [
        "/* Auto-generated by gen_boot_images.py — DO NOT COMMIT */",
        f"#ifndef {guard}",
        f"#define {guard}",
        "#include <stdint.h>",
        *(fmt_c_array(name, data) for name, data in arrays),
        "#endif",
    ]
    path.write_text("\n\n".join(body) + "\n")


def _inputs_digest():
    h = hashlib.sha256()
    for p in (Path(__file__).resolve(), KEYTOOLS_DIR / "keygen.c", KEYTOOLS_DIR / "sign.c"):
        if p.is_file():
            h.update(p.read_bytes())
    return h.hexdigest()


def generate():
    GEN_DIR.mkdir(parents=True, exist_ok=True)
    sentinel = GEN_DIR / "boot_images_gen.h"
    stamp = GEN_DIR / ".fixtures.sha256"
    digest = _inputs_digest()
    profile_headers = [
        GEN_DIR / "boot_images_ed25519_sha256_aes128.h",
        GEN_DIR / "boot_images_ecc256_sha384_aes256.h",
        GEN_DIR / "boot_images_ed25519_sha256_chacha.h",
    ]
    if (
        sentinel.is_file()
        and stamp.is_file()
        and stamp.read_text().strip() == digest
        and all(h.is_file() for h in profile_headers)
    ):
        return

    keygen_bin, sign_bin = build_host_tools()
    work = GEN_DIR / "work"
    work.mkdir(parents=True, exist_ok=True)

    # 1. Generate deterministic payloads (16 KiB & 64 KiB)
    fw_16k = work / "fw_16k.bin"
    fw_64k = work / "fw_64k.bin"
    fw_16k.write_bytes(make_payload(16384, 0x20260016))
    fw_64k.write_bytes(make_payload(65536, 0x20260064))

    # 2. Generate Ed25519 and ECC P-256 keypairs
    ks_ed = work / "ks_ed25519"
    ks_ecc = work / "ks_ecc256"
    ks_ed.mkdir(exist_ok=True)
    ks_ecc.mkdir(exist_ok=True)
    ed_key = work / "ed25519.der"
    ecc_key = work / "ecc256.der"
    for p in (ed_key, ecc_key, ks_ed / "keystore.c", ks_ecc / "keystore.c"):
        if p.exists():
            p.unlink()

    run([keygen_bin, "--ed25519", "-g", ed_key, "-keystoreDir", ks_ed], cwd=work)
    run([keygen_bin, "--ecc256", "-g", ecc_key, "-keystoreDir", ks_ecc], cwd=work)

    pubkey_ed25519 = extract_pubkey_from_keystore(ks_ed / "keystore.c")[:32]
    pubkey_ecc256 = extract_pubkey_from_keystore(ks_ecc / "keystore.c")[:64]

    # 3. Write symmetric secret files (key || nonce)
    sec_aes128 = work / "secret_aes128.bin"
    sec_aes256 = work / "secret_aes256.bin"
    sec_chacha = work / "secret_chacha.bin"
    sec_aes128.write_bytes(AES128_KEY + AES128_NONCE)
    sec_aes256.write_bytes(AES256_KEY + AES256_NONCE)
    sec_chacha.write_bytes(CHACHA_KEY + CHACHA_NONCE)

    def sign_image(fw_path, key_path, flags, ver):
        # Copy fw to a unique stem so outputs don't collide
        tag = "_".join(f.lstrip("-") for f in flags if not f.startswith("/"))
        local_fw = work / f"{fw_path.stem}_{tag}.bin"
        local_fw.write_bytes(fw_path.read_bytes())
        cmd = [sign_bin, *flags, local_fw, key_path, str(ver)]
        run(cmd, cwd=work)
        signed = work / f"{local_fw.stem}_v{ver}_signed.bin"
        enc = work / f"{local_fw.stem}_v{ver}_signed_and_encrypted.bin"
        return signed.read_bytes(), (enc.read_bytes() if enc.is_file() else None)

    # Profile A: Ed25519 + SHA-256 + AES-128-CTR
    ed_16k_signed, ed_16k_aes128 = sign_image(
        fw_16k, ed_key, ["--ed25519", "--sha256", "--aes128", "--encrypt", str(sec_aes128)], 1
    )
    ed_64k_signed, ed_64k_aes128 = sign_image(
        fw_64k, ed_key, ["--ed25519", "--sha256", "--aes128", "--encrypt", str(sec_aes128)], 2
    )

    # Profile B: ECC256 + SHA-384 + AES-256-CTR
    ecc_16k_signed, ecc_16k_aes256 = sign_image(
        fw_16k, ecc_key, ["--ecc256", "--sha384", "--aes256", "--encrypt", str(sec_aes256)], 1
    )
    ecc_64k_signed, ecc_64k_aes256 = sign_image(
        fw_64k, ecc_key, ["--ecc256", "--sha384", "--aes256", "--encrypt", str(sec_aes256)], 2
    )

    # Profile C: Ed25519 + SHA-256 + ChaCha20
    ch_16k_signed, ch_16k_enc = sign_image(
        fw_16k, ed_key, ["--ed25519", "--sha256", "--chacha", "--encrypt", str(sec_chacha)], 1
    )
    ch_64k_signed, ch_64k_enc = sign_image(
        fw_64k, ed_key, ["--ed25519", "--sha256", "--chacha", "--encrypt", str(sec_chacha)], 2
    )

    write_profile_header(
        GEN_DIR / "boot_images_ed25519_sha256_aes128.h",
        "BOOT_IMAGES_ED25519_SHA256_AES128_H",
        [
            ("wb_pubkey_ed25519", pubkey_ed25519),
            ("wb_aes128_key", AES128_KEY),
            ("wb_aes128_nonce", AES128_NONCE),
            ("wb_img_ed25519_sha256_16k", ed_16k_signed),
            ("wb_img_ed25519_sha256_64k", ed_64k_signed),
            ("wb_img_aes128_16k", ed_16k_aes128),
            ("wb_img_aes128_64k", ed_64k_aes128),
        ],
    )
    write_profile_header(
        GEN_DIR / "boot_images_ecc256_sha384_aes256.h",
        "BOOT_IMAGES_ECC256_SHA384_AES256_H",
        [
            ("wb_pubkey_ecc256", pubkey_ecc256),
            ("wb_aes256_key", AES256_KEY),
            ("wb_aes256_nonce", AES256_NONCE),
            ("wb_img_ecc256_sha384_16k", ecc_16k_signed),
            ("wb_img_ecc256_sha384_64k", ecc_64k_signed),
            ("wb_img_aes256_16k", ecc_16k_aes256),
            ("wb_img_aes256_64k", ecc_64k_aes256),
        ],
    )
    write_profile_header(
        GEN_DIR / "boot_images_ed25519_sha256_chacha.h",
        "BOOT_IMAGES_ED25519_SHA256_CHACHA_H",
        [
            ("wb_pubkey_ed25519", pubkey_ed25519),
            ("wb_chacha_key", CHACHA_KEY),
            ("wb_chacha_nonce", CHACHA_NONCE),
            ("wb_img_chacha_plain_16k", ch_16k_signed),
            ("wb_img_chacha_plain_64k", ch_64k_signed),
            ("wb_img_chacha_16k", ch_16k_enc),
            ("wb_img_chacha_64k", ch_64k_enc),
        ],
    )

    # Umbrella header dispatching by active profile macro
    sentinel.write_text(
        "/* Auto-generated by gen_boot_images.py — DO NOT COMMIT */\n"
        "#ifndef BOOT_IMAGES_GEN_H\n"
        "#define BOOT_IMAGES_GEN_H\n"
        "#if defined(WB_PROFILE_ED25519_SHA256_AES128)\n"
        "#include \"boot_images_ed25519_sha256_aes128.h\"\n"
        "#elif defined(WB_PROFILE_ECC256_SHA384_AES256)\n"
        "#include \"boot_images_ecc256_sha384_aes256.h\"\n"
        "#elif defined(WB_PROFILE_ED25519_SHA256_CHACHA)\n"
        "#include \"boot_images_ed25519_sha256_chacha.h\"\n"
        "#else\n"
        "#error \"Define a WB_PROFILE_* macro\"\n"
        "#endif\n"
        "#endif /* BOOT_IMAGES_GEN_H */\n"
    )
    stamp.write_text(digest + "\n")
    print(f"Generated wolfBoot fixture headers in {GEN_DIR}")


if __name__ == "__main__":
    generate()
