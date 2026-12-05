#!/usr/bin/env python3
"""HyperNova: test, build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py          parameters, DSP tests, native build, skin + previews, native + arm32 + arm64,
                                       validation, host_sim, zip
    python tools/build_all.py test     parameters and DSP tests only

Run it with a Python that has Pillow (the skin is drawn from code). The project lives in <sdk>/plugins/HyperNova; set
MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else. Works on Windows, macOS and Linux.
On Linux / WSL, tools/check_linux.sh adds the sanitizer and end-to-end checks.

Set HN_ROM_ZIP=<your Supernova II OS EPROM pack (.zip or .bin)> to run the ROM tests on your own images: the file is
read where it is (never copied into the project); the decoder is compared with tools/romtool.py (build/vectors.txt) and a
few factory programs are rendered to build/demo_*.wav. Without it the ROM tests are skipped.
"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
NAME = "HyperNova"
SLUG = "hypernova"
# The pick-lists open over the page, so the validator sees them crossing the Q-Link frames underneath: expected (they
# only show while "Open List" names them). Those warnings are counted; any other warning stops the build.
LIST_WARNING = 'cuts through the control "list '


def step(title, cmd, cwd=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd)
    if r != 0:
        sys.exit("FAILED: " + title)


def rom_vectors():
    """With HN_ROM_ZIP set, check the user's pack and write build/vectors.txt for the decoder comparison."""
    os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
    vectors = os.path.join(PROJ, "build", "vectors.txt")
    rom = os.environ.get("HN_ROM_ZIP", "")
    if not rom:
        print("== no EPROM pack given (set HN_ROM_ZIP): ROM tests are skipped", flush=True)
        if os.path.exists(vectors):
            os.remove(vectors)
        return
    if not os.path.isfile(rom):
        sys.exit("HN_ROM_ZIP=%s: no such file" % rom)
    print("== your EPROM pack (read in place, never copied into the project): " + rom, flush=True)
    r = subprocess.run([sys.executable, os.path.join(HERE, "romtool.py"), "check", rom], capture_output=True, text=True)
    for line in r.stdout.splitlines():
        if "programs" in line or "differences" in line:
            print(line)
    if r.returncode:
        print(r.stdout + r.stderr)
        sys.exit("FAILED: romtool.py check")
    subprocess.check_call([sys.executable, os.path.join(HERE, "romtool.py"), "vectors", rom, vectors],
                          stdout=subprocess.DEVNULL)


def validate(build):
    print("== native + arm32 + arm64, validate", flush=True)
    r = subprocess.run(build, capture_output=True, text=True)
    out = r.stdout + r.stderr
    with open(os.path.join(PROJ, "build", "validate.log"), "w", encoding="utf-8") as f:
        f.write(out)
    if r.returncode:
        print(out)
        sys.exit("FAILED: native + arm32 + arm64, validate")
    lines = out.splitlines()
    for line in lines:
        if any(k in line for k in ("errors", "warnings", "Build finished", "WARN", "ERROR")) and LIST_WARNING not in line:
            print(line)
    lists = sum(LIST_WARNING in line for line in lines)
    print("(%d of the warnings are pick-lists lying over Q-Link frames, by design)" % lists)
    other = sum("WARN" in line and LIST_WARNING not in line for line in lines)
    if other:
        sys.exit("unexpected validator warnings: %d (build/validate.log)" % other)


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    step("parameters (tools/spec.py -> src/hn_params.h)", [sys.executable, os.path.join(HERE, "gen_params.py")])
    rom_vectors()
    step("DSP tests", [sys.executable, os.path.join(HERE, "run_tests.py")])
    if len(sys.argv) > 1 and sys.argv[1] == "test":
        return
    build = [sys.executable, os.path.join(SDK, "tools", "build.py"), PROJ]
    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    step("native build (parameter list for the skin)", build + ["--target", "native"])
    step("skin: Supernova II-style panel pages",
         [sys.executable, os.path.join(HERE, "make_skin.py"), os.path.join(PROJ, "build", "params.json"),
          os.path.join(PROJ, "skins"), "--preview", os.path.join(PROJ, "docs", "skin-preview")])
    validate(build)
    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    host = os.path.join(SDK, ".sdk-tools", "host_sim" + (".exe" if os.name == "nt" else ""))
    step("host_sim (the MPC host's load sequence and quirks)",
         [host, os.path.join(PROJ, "build", "native", SLUG + ext), "test", "--wav", os.path.join(PROJ, "build", "test.wav")])
    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    step("package (dist/)", [sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                             "--out", os.path.join(PROJ, "dist")])
    print("\nOutput: " + os.path.join(PROJ, "build", "GreasyCratez - VST - " + NAME))


if __name__ == "__main__":
    main()
