import argparse
import glob
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FLASHER_DIR = os.path.join(ROOT, "flasher")
BLOB = os.path.join(ROOT, "toolbox", "picofly_flasher_blob.c")
STAMP = os.path.join(ROOT, "toolbox", "picofly_flasher_blob.stamp")
CACHE = os.path.join(ROOT, ".flasher-cache")

SDK_URL = "https://github.com/raspberrypi/pico-sdk"
SDK_TAG = "2.3.1"

TAG = b"PF_FLASHER_TAG_V1"
MAX_FLASHER = 0x1C0 * 512

USK_FILES = [
    "board_detect.c", "board_detect.h", "boot_detect.c", "boot_detect.h", "config.c", "config.h",
    "fuses.c", "fuses.h", "glitch.c", "glitch.h", "misc.c", "misc.h", "payload.c", "pio_upload.c",
    "pio_upload.h", "pins.h", "mmc_defs.h", "emmc.pio", "ws2812.pio",
]
SHARED = [os.path.join(ROOT, "toolbox", "pf_common.c"), os.path.join(ROOT, "toolbox", "pf_common.h")]


def log(msg):
    print("[flasher] " + msg, flush=True)


class Missing(Exception):
    pass


def run(cmd, env=None, cwd=None, quiet=True):
    p = subprocess.run(cmd, env=env, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    if p.returncode and quiet:
        tail = "\n".join(p.stdout.splitlines()[-40:])
        raise RuntimeError("command failed (%d): %s\n%s" % (p.returncode, " ".join(cmd), tail))
    return p


def input_files(usk_dir):
    files = []
    for dirpath, dirs, names in os.walk(FLASHER_DIR):
        dirs[:] = sorted(d for d in dirs if d != "usk")
        files += [os.path.join(dirpath, n) for n in sorted(names)]
    files += [os.path.join(usk_dir, n) for n in USK_FILES]
    files += SHARED
    files.append(os.path.abspath(__file__))
    return files


def inputs_hash(usk_dir):
    h = hashlib.sha256()
    for f in input_files(usk_dir):
        if not os.path.exists(f):
            raise Missing("flasher input missing: " + f)
        with open(f, "rb") as fh:
            data = fh.read()
        h.update(os.path.basename(f).encode() + b"\0" + data.replace(b"\r\n", b"\n") + b"\0")
    return h.hexdigest()


def blob_meta():
    meta = {}
    try:
        with open(STAMP, "r") as f:
            head = f.read(2000)
    except OSError:
        return meta
    for key in ("inputs-sha256", "stamp"):
        m = re.search(r"%s: ([0-9a-f]+)" % key, head)
        if m:
            meta[key] = m.group(1)
    return meta


def write_blob(fw, inputs, stamp, info):
    size, crc = struct.unpack("<II", fw[:8])
    assert size + 8 == len(fw) and zlib.crc32(fw[8:]) == crc
    assert TAG in fw, "not a usk flasher image (tag missing)"
    assert len(fw) <= MAX_FLASHER, "flasher too large for a firmware slot"
    rows = ["\t" + ", ".join("0x%02x" % b for b in fw[i:i + 16]) + "," for i in range(0, len(fw), 16)]
    text = (
        "#include \"picofly_flasher_blob.h\"\n\n"
        "const unsigned char picofly_flasher_bin[] = {\n%s\n};\n"
        "const unsigned int picofly_flasher_bin_len = sizeof(picofly_flasher_bin);\n"
    ) % "\n".join(rows)
    meta = (
        "flasher: %d bytes, crc32 0x%08x\n"
        "inputs-sha256: %s\n"
        "stamp: %s\n"
        "built with: %s\n"
    ) % (len(fw), crc, inputs, stamp, info)
    with open(STAMP, "w", newline="\n") as f:
        f.write(meta)
    old = None
    if os.path.exists(BLOB):
        with open(BLOB, "r") as f:
            old = f.read()
    if old == text:
        os.utime(BLOB, None)
        log("blob unchanged")
        return
    with open(BLOB, "w", newline="\n") as f:
        f.write(text)
    log("wrote toolbox/picofly_flasher_blob.c (%d bytes, crc32 %08x)" % (len(fw), crc))


def probe_toolchain(gcc):
    with tempfile.TemporaryDirectory() as td:
        out = os.path.join(td, "probe.elf")
        try:
            p = subprocess.run([gcc, "-mcpu=cortex-m0plus", "-mthumb", "--specs=nosys.specs", "-x", "c", "-", "-o", out],
                               input="int main(void){return 0;}\n", stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               universal_newlines=True)
        except OSError:
            return False
        return p.returncode == 0 and os.path.exists(out)


def find_toolchain():
    cands = []
    tp = os.environ.get("PICO_TOOLCHAIN_PATH")
    if tp:
        cands += [os.path.join(tp, "bin"), tp]
    w = shutil.which("arm-none-eabi-gcc")
    if w:
        cands.append(os.path.dirname(w))
    for d in ("/usr/bin", "/usr/local/bin", "/opt/homebrew/bin", "/usr/local/gcc-arm-none-eabi/bin"):
        cands.append(d)
    seen = set()
    for d in cands:
        if d in seen:
            continue
        seen.add(d)
        gcc = shutil.which("arm-none-eabi-gcc", path=d)
        if gcc and probe_toolchain(gcc):
            ver = run([gcc, "--version"]).stdout.splitlines()[0].strip()
            return d, ver
    raise Missing("no arm-none-eabi-gcc able to target Cortex-M0+ found (devkitARM alone is not enough); "
                  "install gcc-arm-none-eabi or set PICO_TOOLCHAIN_PATH")


def sdk_id(path):
    try:
        p = run(["git", "-C", path, "describe", "--tags", "--always"], quiet=False)
        if p.returncode == 0 and p.stdout.strip():
            return p.stdout.strip()
    except OSError:
        pass
    return os.path.basename(os.path.normpath(path))


def sdk_version(path):
    try:
        with open(os.path.join(path, "pico_sdk_version.cmake")) as f:
            txt = f.read()
        parts = [re.search(r"PICO_SDK_VERSION_%s\s+(\d+)" % k, txt) for k in ("MAJOR", "MINOR", "REVISION")]
        if all(parts):
            return ".".join(m.group(1) for m in parts)
    except OSError:
        pass
    return None


def find_sdk(arg):
    path = arg or os.environ.get("FLASHER_SDK")
    if not path:
        env = os.environ.get("PICO_SDK_PATH")
        if env:
            ver = sdk_version(env)
            if ver == SDK_TAG:
                path = env
            else:
                log("ignoring PICO_SDK_PATH=%s (SDK %s, this flasher is built with %s); "
                    "set FLASHER_SDK to force it" % (env, ver or "unknown version", SDK_TAG))
    if path:
        if not os.path.isfile(os.path.join(path, "external", "pico_sdk_import.cmake")):
            raise RuntimeError("%s is not a Pico SDK" % path)
        return path
    path = os.path.join(CACHE, "pico-sdk-" + SDK_TAG)
    if os.path.isfile(os.path.join(path, "external", "pico_sdk_import.cmake")):
        return path
    if not shutil.which("git"):
        raise Missing("git not found - cannot fetch the Pico SDK (or set FLASHER_SDK to a checkout)")
    log("cloning Pico SDK %s into .flasher-cache/ (one time)..." % SDK_TAG)
    os.makedirs(CACHE, exist_ok=True)
    tmp = path + ".part"
    shutil.rmtree(tmp, ignore_errors=True)
    p = run(["git", "clone", "--quiet", "--depth", "1", "--branch", SDK_TAG, SDK_URL, tmp], quiet=False)
    if p.returncode:
        shutil.rmtree(tmp, ignore_errors=True)
        raise Missing("could not clone %s (%s)" % (SDK_URL, p.stdout.strip().splitlines()[-1] if p.stdout.strip() else "no output"))
    os.rename(tmp, path)
    return path


SCRUB_ENV = ("CC", "CXX", "CPP", "AS", "AR", "LD", "NM", "OBJCOPY", "OBJDUMP", "STRIP", "RANLIB", "SIZE", "READELF",
             "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "ASFLAGS", "MAKEFLAGS", "MFLAGS", "MAKELEVEL", "MAKEOVERRIDES",
             "GNUMAKEFLAGS", "PICO_TOOLCHAIN_PATH")


def build(sdk, tc_dir, usk_dir, jobs):
    key = hashlib.sha1((sdk + "|" + usk_dir).encode()).hexdigest()[:8]
    bdir = os.path.join(CACHE, "build-" + key)
    env = {k: v for k, v in os.environ.items() if k not in SCRUB_ENV}
    env["PICO_SDK_PATH"] = sdk
    env["PATH"] = tc_dir + os.pathsep + env.get("PATH", "")
    if not shutil.which("cmake", path=env["PATH"]):
        raise Missing("cmake not found")
    log("configuring...")
    run(["cmake", "-S", FLASHER_DIR, "-B", bdir, "-G", "Unix Makefiles", "-DCMAKE_BUILD_TYPE=MinSizeRel",
         "-DPICO_SDK_PATH=" + sdk, "-DPICO_NO_PICOTOOL=1", "-DUSK_DIR=" + usk_dir, "-DPF_COMMON_DIR=" + os.path.join(ROOT, "toolbox")], env=env)
    log("compiling...")
    run(["cmake", "--build", bdir, "--parallel", str(jobs)], env=env)
    binp = os.path.join(bdir, "usk_flasher.bin")
    if not os.path.isfile(binp):
        raise RuntimeError("build finished but usk_flasher.bin is missing")
    with open(binp, "rb") as f:
        raw = f.read()
    return struct.pack("<II", len(raw), zlib.crc32(raw)) + raw


def main():
    ap = argparse.ArgumentParser(description="Build the usk flasher and embed it into toolbox/picofly_flasher_blob.c")
    ap.add_argument("--embed", metavar="FILE", help="embed an existing flasher.bin instead of building")
    ap.add_argument("--strict", action="store_true")
    ap.add_argument("--force", action="store_true", help="rebuild even if up to date")
    ap.add_argument("--sdk-dir")
    ap.add_argument("--usk-dir")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 2)
    args = ap.parse_args()

    strict = args.strict or os.environ.get("FLASHER_STRICT") == "1"
    usk_dir = os.path.abspath(args.usk_dir or os.environ.get("USK_DIR") or os.path.join(FLASHER_DIR, "usk"))

    if args.embed:
        with open(args.embed, "rb") as f:
            write_blob(f.read(), "manual", "manual", "prebuilt file " + os.path.basename(args.embed))
        return 0

    if os.environ.get("FLASHER_SKIP") == "1":
        log("FLASHER_SKIP=1: using the checked-in blob")
        return 0

    meta = blob_meta()
    try:
        inputs = inputs_hash(usk_dir)
        try:
            tc_dir, gcc_ver = find_toolchain()
            sdk = find_sdk(args.sdk_dir)
        except Missing as e:
            if strict or not os.path.exists(BLOB):
                log("ERROR: %s" % e)
                return 1
            state = "matches" if meta.get("inputs-sha256") == inputs else "DOES NOT MATCH"
            log("WARNING: %s" % e)
            log("WARNING: using the checked-in flasher blob, which %s the current flasher sources" % state)
            return 0
        stamp = hashlib.sha256((inputs + "|" + sdk_id(sdk) + "|" + gcc_ver).encode()).hexdigest()
        if meta.get("stamp") == stamp and not args.force:
            os.utime(BLOB, None)
            log("up to date (sdk %s)" % sdk_id(sdk))
            return 0
        try:
            fw = build(sdk, tc_dir, usk_dir, args.jobs)
        except Missing as e:
            if strict or not os.path.exists(BLOB):
                log("ERROR: %s" % e)
                return 1
            log("WARNING: %s - using the checked-in flasher blob" % e)
            return 0
        write_blob(fw, inputs, stamp, "%s, Pico SDK %s" % (gcc_ver, sdk_id(sdk)))
        return 0
    except Missing as e:
        log("ERROR: %s" % e)
        return 1
    except RuntimeError as e:
        log("ERROR: %s" % e)
        log("(set FLASHER_SKIP=1 to build the toolbox with the checked-in flasher blob anyway)")
        return 1


if __name__ == "__main__":
    sys.exit(main())
