"""Render the screen layout (src/ui.cpp) to PNG files on the host computer.
No device is necessary.

Requirements: pip install ziglang pillow
Usage (from any shell):   python tools/preview/preview.py [output_dir]
The default output directory is tools/preview/out (not in git).
"""
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
GFX = os.path.join(ROOT, ".pio", "libdeps", "seeed_xiao_esp32c3", "Adafruit GFX Library", "src")


def main():
    out = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(HERE, "out")

    try:
        import ziglang  # noqa: F401
        from PIL import Image
    except ImportError as e:
        sys.exit(f"Missing package ({e.name}). Run: {sys.executable} -m pip install ziglang pillow")

    if not os.path.isdir(GFX):
        sys.exit("Adafruit GFX not found in .pio/libdeps. Build the firmware one time first (pio run).")

    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, "preview.exe" if os.name == "nt" else "preview")

    # 32-bit target: Adafruit GFX reads font pointers as 32-bit values.
    target = ["-target", "x86-windows-gnu"] if os.name == "nt" else ["-m32"]
    cmd = [sys.executable, "-m", "ziglang", "c++", *target, "-std=c++17", "-O1", "-DARDUINO=100", "-w",
           "-I", os.path.join(HERE, "stubs"), "-I", GFX, "-I", os.path.join(ROOT, "src"),
           os.path.join(HERE, "preview.cpp"), os.path.join(ROOT, "src", "ui.cpp"),
           os.path.join(GFX, "Adafruit_GFX.cpp"), "-o", exe]
    print("Compile...")
    subprocess.run(cmd, check=True)

    subprocess.run([exe, out], check=True)

    for p in glob.glob(os.path.join(out, "*.pgm")):
        Image.open(p).save(p[:-4] + ".png")
        os.remove(p)
    print(f"PNG files are in {out}")


if __name__ == "__main__":
    main()
