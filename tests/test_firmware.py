"""The small parts of the buttons' firmware, on a computer: the PIN and text editors, the log, and the update
manifest, as the release signer writes it. (The buttons as a whole: test_buttons.py.)
Run: python3 tests/test_firmware.py"""
import os, subprocess, sys, tempfile

FIRMWARE = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "firmware")
SIGN = [sys.executable, os.path.join(FIRMWARE, "sign_release.py")]
BOARDS = ("m5stack-core", "other-board")

with tempfile.TemporaryDirectory() as tmp:
    def there(name):
        return os.path.join(tmp, name)

    for part in ("pin_editor", "text_editor", "log", "manifest"):
        subprocess.check_call(["c++", "-std=c++17", "-Wall", os.path.join(FIRMWARE, "test_host", part + "_test.cpp"), "-o", there(part)])
        subprocess.check_call([there(part)])

    # the M5 and the release signer agree on what is signed, for every board in update.ini
    subprocess.check_call(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", there("key")])
    manifest = "# test\n"
    for board in BOARDS:
        image = there(f"agrigate-clean-{board}-0.0.1.bin")
        with open(image, "wb") as f:
            f.write(os.urandom(3000))
        manifest += subprocess.check_output([*SIGN, image, "--key", there("key"), "--board", board, "--version", "0.0.1", "--build", "7"], text=True)
    assert "file=agrigate-clean-m5stack-core-0.0.1.bin" in manifest, manifest
    with open(there("update.ini"), "w") as f:
        f.write(manifest)
    signer = subprocess.check_output([*SIGN, "--message", there("update.ini")], text=True)
    m5 = "".join(subprocess.check_output([there("manifest"), board], input=manifest, text=True) for board in BOARDS)
    assert signer == m5, signer + m5
    print("ok   the signer and the M5 sign the same text")
