"""Record the firmware's real QEMU console output and turn it into the demo GIF.

This is *not* a screen capture of a fake session: the text that is rendered is
captured verbatim from the stdout of `qemu-system-arm` running build/firmware.elf.
The animation just replays it line by line, so the GIF can never disagree with
what the firmware actually prints.

    python tools/record_demo.py              # -> docs/images/demo.gif
    python tools/record_demo.py --keep-log   # also writes build/console.log
"""
import argparse
import os
import re
import subprocess
import sys
import time

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build")
ELF = os.path.join(BUILD, "firmware.elf")
OUT_DIR = os.path.join(ROOT, "docs", "images")

QEMU_CANDIDATES = [
    os.path.join(ROOT, ".tools", "qemu", "qemu-system-arm.exe"),
    "qemu-system-arm",
]


def find_qemu():
    for cand in QEMU_CANDIDATES:
        if os.path.sep in cand:
            if os.path.exists(cand):
                return cand
        else:
            from shutil import which

            if which(cand):
                return cand
    raise SystemExit("qemu-system-arm not found")


def capture(duration=8.0):
    """Run the firmware under QEMU and return everything it printed."""
    qemu = find_qemu()
    cmd = [
        qemu,
        "-M", "mps2-an385",
        "-cpu", "cortex-m3",
        "-display", "none",
        "-monitor", "none",
        "-serial", "stdio",
        "-semihosting-config", "enable=off",
        "-no-reboot",
        "-kernel", ELF,
    ]
    print("  RUN", " ".join(cmd))
    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        cwd=ROOT,
    )

    data = b""
    deadline = time.time() + duration
    sentinel = b"halting"
    while time.time() < deadline:
        line = proc.stdout.readline()
        if not line:
            if proc.poll() is not None:
                break
            time.sleep(0.02)
            continue
        data += line
        if sentinel in data:
            break
    try:
        proc.kill()
    except Exception:  # noqa: BLE001
        pass
    proc.wait(timeout=5)

    text = data.decode("utf-8", "replace")
    # QEMU may mix in monitor text when the mux is used; we run with
    # -monitor none so anything that is not from the UART can be dropped when
    # it does not look like our output.
    return text.replace("\r\n", "\n")


def load_font(size):
    for path in (
        r"C:\Windows\Fonts\consola.ttf",
        r"C:\Windows\Fonts\cour.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/System/Library/Fonts/Menlo.ttc",
    ):
        if os.path.exists(path):
            return ImageFont.truetype(path, size)
    return ImageFont.load_default()


WIDTH = 960
BG = (13, 16, 23)
FG = (208, 214, 222)
DIM = (120, 130, 145)
GREEN = (126, 214, 143)
CYAN = (125, 200, 230)
AMBER = (235, 190, 110)
RED = (235, 120, 120)
TITLE_BG = (28, 33, 45)

LINE_H = 15
FONT_SIZE = 13
TOP = 46


def colour_for(line):
    if line.startswith(("=", "!")):
        return CYAN
    if "VERDICT" in line:
        return GREEN
    if line.strip().startswith("[CHECK"):
        return AMBER
    if "->" in line:
        return GREEN if "real" in line or "PRESENT" in line else AMBER
    if line.startswith("[BOOT]") or line.startswith("[SUM]") or line.startswith("[INFO]"):
        return CYAN
    return FG


def render(lines, total_lines, cursor=False):
    """Draw the whole transcript on a canvas tall enough to hold it, so that
    nothing scrolls out of view."""
    height = max(320, TOP + total_lines * LINE_H + 18)
    img = Image.new("RGB", (WIDTH, height), BG)
    d = ImageDraw.Draw(img)
    font = load_font(FONT_SIZE)
    small = load_font(12)

    # title bar
    d.rectangle([0, 0, WIDTH, 30], fill=TITLE_BG)
    for i, c in enumerate((RED, AMBER, GREEN)):
        d.ellipse([12 + i * 20, 10, 24 + i * 20, 22], fill=c)
    d.text((WIDTH // 2 - 170, 9),
           "tools\\run.ps1  ==  make run  (qemu-system-arm -M mps2-an385)",
           font=small, fill=DIM)

    for i, line in enumerate(lines):
        y = TOP + i * LINE_H
        d.text((18, y), line.rstrip(), font=font, fill=colour_for(line))
        if cursor and i == len(lines) - 1:
            w = d.textlength(line.rstrip(), font=font)
            d.rectangle([20 + w, y + 2, 28 + w, y + 12], fill=GREEN)
    return img


def build_gif(text, out_gif, log_path=None):
    if log_path:
        with open(log_path, "w", encoding="utf-8") as f:
            f.write(text)

    lines = text.split("\n")
    while lines and not lines[-1].strip():
        lines.pop()
    if not lines:
        raise SystemExit("no console output captured")

    total = len(lines)
    frames = []
    # reveal several lines per frame so the GIF stays small
    step = 4
    for n in range(step, total + step, step):
        frames.append(render(lines[:n], total, cursor=True))
    frames.append(render(lines, total, cursor=False))
    # hold the final screen for a moment
    for _ in range(10):
        frames.append(render(lines, total, cursor=False))

    # one still image for the README
    os.makedirs(OUT_DIR, exist_ok=True)
    png = os.path.join(OUT_DIR, "console.png")
    render(lines, total, cursor=False).save(png)
    print("  wrote", png)

    frames[0].save(
        out_gif,
        save_all=True,
        append_images=frames[1:],
        duration=[120] * (len(frames) - 11) + [400] * 10 + [3000],
        loop=0,
        optimize=True,
    )
    print("  wrote", out_gif,
          f"({len(frames)} frames, {os.path.getsize(out_gif)/1e3:.0f} kB, "
          f"{frames[0].size[0]}x{frames[0].size[1]})")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--duration", type=float, default=8.0)
    ap.add_argument("--keep-log", action="store_true")
    ap.add_argument("--out", default=os.path.join(OUT_DIR, "demo.gif"))
    args = ap.parse_args()

    if not os.path.exists(ELF):
        raise SystemExit(f"{ELF} not found - build first (make / tools\\build.ps1)")

    os.makedirs(OUT_DIR, exist_ok=True)
    text = capture(args.duration)
    log = os.path.join(BUILD, "console.log") if args.keep_log else None
    build_gif(text, args.out, log)


if __name__ == "__main__":
    main()
