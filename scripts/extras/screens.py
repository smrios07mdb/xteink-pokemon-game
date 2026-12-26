#!/usr/bin/env python3
"""Take a picture of every extras screen in the simulator and compare it with the committed one.

    python3 scripts/extras/screens.py --check     # compare; diff pictures on a mismatch
    python3 scripts/extras/screens.py --update    # rewrite the committed pictures

Add --no-build to use the simulator that is already built, --only NAME to run
part of the tours. The pictures are in test/extras_screens/golden/.

The saves are throwaway ones, made by test/extras_screens/ExtrasScreenSave.cpp
from the compat test's fixture. CROSSINK_SIMULATOR_FIXED_TIME holds the clock
still and fixes the dice (src/simulator/SimulatorRepeatable.cpp). Needs the art pack in fs_/pokemon (CLAUDE.md, Commands).
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))

from run_simulator_smoke_test import (  # noqa: E402
    CRASH_PATTERNS,
    POKEMON_ART_ERROR_PATTERNS,
    prepare_pokemon_assets,
    program_path,
)

ENV_NAME = "pokemon-x4-pro-simulator"
GOLDEN = ROOT / "test" / "extras_screens" / "golden"
OUTPUT = ROOT / "build" / "extras-screens"
FIXED_TIME = 1798128000  # 2026-12-24 16:00 UTC

# What the throwaway save program is made of: no CMake, so it builds in seconds.
SEEDER_SOURCES = (
    "test/extras_screens/ExtrasScreenSave.cpp",
    *(f"lib/Pokemon/Pokemon{name}.cpp" for name in (
        "Types", "Species", "Game", "StoreCodec", "Crc32", "ItemData", "Extras", "ExtrasCodec", "ExtrasAwards",
        "IvEvStoreCodec")),
    "src/pokemon/PokemonStore.cpp",
    "src/pokemon/PokemonExtrasStore.cpp",
    "src/pokemon/PokemonIvEvStore.cpp",
)
SEEDER_INCLUDES = ("test/pokemon_store/stubs", "src", "lib", "lib/Pokemon", "lib/MemoryBudget", "test")
SEEDER_DEFINES = ("CROSSINK_ENABLE_POKEMON=1", "CROSSINK_POKEMON_EXTRAS=1", "POKEMON_SERVICE_HOST_TEST=1")

# Milliseconds. A picture that differs or is missing is tried once more with
# everything SLOW times slower, because a busy machine can run past a tap. A real
# change fails both times. A crash, hang or logged error is never tried again.
BOOT_MS = 3500
STEP_MS = 900
SHOT_MS = 700
SLOW = 3
SECOND_LOOK = 2  # --update takes everything twice, the second time this much slower
SLEEP_SHOTS = 60  # one every SLEEP_SHOT_MS after the power key; the last one saved is the sleep screen
SLEEP_SHOT_MS = 25

# Tap positions, in portrait pixels (480x800). Buttons are 64 px apart.
HOME_BAND = "TAP:200,335"


def grid(index: int) -> str:
    """Button `index` of the Pokemon menu, two to a row."""
    return f"TAP:{120 if index % 2 == 0 else 356},{125 + 64 * (index // 2)}"


def row(index: int) -> str:
    """Row `index` of a list or of a one-column screen."""
    return f"TAP:238,{125 + 64 * index}"


PC_BOX, GYM_BATTLE, TRAINER_CARD, SETTINGS = grid(2), grid(5), grid(6), grid(7)
QUESTS, TRADE, SAFARI, RIVAL = grid(8), grid(9), grid(10), grid(11)
NEXT_PAGE = "SWIPE:240,650,240,150,300"
# Home > Settings > System > Restore game copy.
OPEN_RESTORE = ("TAP:200,665", "TAP:400,107", NEXT_PAGE, "TAP:238,527")


@dataclass(frozen=True)
class Tour:
    """One simulator run: a save, then taps and pictures ("SHOT name") in order."""

    save: str
    steps: tuple[str, ...]
    copies: tuple[str, ...] = ()  # folders in /.crosspoint-backups, each with a copy of the save
    locked: str = ""  # a file of the save that cannot be written, as on a failing card

    def shots(self) -> list[str]:
        return [step.split(" ", 1)[1] for step in self.steps if step.startswith(("SHOT ", "SLEEP "))]


BACK = "BACK"
TOURS = {
    "waiting": Tour("waiting", ("SHOT home-band-waiting", HOME_BAND, "SHOT menu-waiting", QUESTS, "SHOT quests", BACK,
                                TRADE, "SHOT trade-offer", "TAP:120,340", "SHOT trade-confirm")),
    "rival": Tour("waiting", (HOME_BAND, RIVAL, "SHOT rival-battle")),
    "safari-ticket": Tour("waiting", (HOME_BAND, SAFARI, "SHOT safari-ticket")),
    "egg": Tour("egg", ("SHOT home-band", HOME_BAND, "SHOT menu-egg")),
    "settings": Tour("fresh", (HOME_BAND, SETTINGS, "SHOT settings", row(5), "SHOT extras-page-1", NEXT_PAGE,
                               "SHOT extras-page-2")),
    "day-care": Tour("box", (HOME_BAND, "SHOT menu-day-care", PC_BOX, "SHOT day-care-box", row(0),
                             "SHOT day-care-actions", grid(0), "SHOT day-care-summary")),
    "safari": Tour("safari", (HOME_BAND, grid(9), "SHOT safari-visit")),
    "champion": Tour("champion", (HOME_BAND, TRAINER_CARD, "SHOT trainer-card", "TAP:240,274", "SHOT awards-page-1",
                                  NEXT_PAGE, "SHOT awards-page-2")),
    "tower": Tour("champion", (HOME_BAND, GYM_BATTLE, "SHOT gym-list-post-game", NEXT_PAGE, row(3),
                               "SHOT battle-tower")),
    "sleep": Tour("sleep", ("SLEEP party-sleep",)),
    "restore": Tour("fresh", (*OPEN_RESTORE, "SHOT restore-list", row(1), "SHOT restore-question", "TAP:240,490",
                              "SHOT restore-failed"),
                    copies=("20261223-0905-2.1.0.2", "20261220-1830-2.1.0.1", "00000000-0001-2.1.0-dev+extras"),
                    locked="pokemon-b.bin"),
    "restore-none": Tour("fresh", (*OPEN_RESTORE, "SHOT restore-no-copies")),
}


# --- Pictures ----------------------------------------------------------------


@dataclass(frozen=True)
class Picture:
    """Black and white, one byte per pixel: 0 is black, 1 is white."""

    width: int
    height: int
    pixels: bytes


def read_bmp(path: Path) -> Picture:
    data = path.read_bytes()
    offset, = struct.unpack_from("<I", data, 10)
    width, height = struct.unpack_from("<ii", data, 18)
    bits, = struct.unpack_from("<H", data, 28)
    if data[:2] != b"BM" or bits != 32:
        raise ValueError(f"{path.name}: expected a 32-bit BMP")
    stride = width * 4
    rows = range(abs(height)) if height < 0 else range(height - 1, -1, -1)
    # The green byte: the simulator only draws grays.
    green = b"".join(data[offset + y * stride + 1:offset + (y + 1) * stride:4] for y in rows)
    return Picture(width, abs(height), green.translate(bytes(1 if level >= 128 else 0 for level in range(256))))


def png_chunk(kind: bytes, body: bytes) -> bytes:
    return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))


def png(width: int, height: int, bits: int, color: int, rows: bytes) -> bytes:
    header = struct.pack(">IIBBBBB", width, height, bits, color, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header) + png_chunk(b"IDAT", zlib.compress(rows, 9)) +
            png_chunk(b"IEND", b""))


def write_png(path: Path, picture: Picture) -> None:
    rows = bytearray()
    padding = b"\0" * (-picture.width % 8)
    for y in range(picture.height):
        line = picture.pixels[y * picture.width:(y + 1) * picture.width] + padding
        rows.append(0)
        rows += int(line.translate(bytes([48, 49]) + bytes(254)), 2).to_bytes(len(line) // 8, "big")
    path.write_bytes(png(picture.width, picture.height, 1, 0, bytes(rows)))


def read_png(path: Path) -> Picture:
    """Reads what write_png() writes, nothing else."""
    data = path.read_bytes()
    width, height, bits, color = struct.unpack_from(">IIBB", data, 16)
    if bits != 1 or color != 0:
        raise ValueError(f"{path} is not a 1-bit picture from this script; run --update")
    packed, offset = b"", 8
    while offset < len(data):
        size, = struct.unpack_from(">I", data, offset)
        if data[offset + 4:offset + 8] == b"IDAT":
            packed += data[offset + 8:offset + 8 + size]
        offset += size + 12
    raw = zlib.decompress(packed)
    stride = (width + 7) // 8 + 1
    pixels = bytearray()
    for y in range(height):
        line = raw[y * stride:(y + 1) * stride]
        if line[0] != 0:
            raise ValueError(f"{path} was saved by another program; run --update")
        text = bin(int.from_bytes(b"\1" + line[1:], "big"))[3:].encode()
        pixels += text[:width].translate(bytes(48) + b"\0\1" + bytes(206))
    return Picture(width, height, bytes(pixels))


def write_diff(path: Path, before: Picture, after: Picture) -> int:
    """Before, after, and the changed pixels in red over a faint "after". Returns how many changed."""
    height = max(before.height, after.height)
    gap = b"\x80\x80\x80" * 8
    changed = 0
    rows = bytearray()

    def line(picture: Picture, y: int) -> bytes:
        return picture.pixels[y * picture.width:(y + 1) * picture.width] if y < picture.height else b""

    for y in range(height):
        old = line(before, y).ljust(before.width, b"\1")
        new = line(after, y).ljust(after.width, b"\1")
        rows.append(0)
        for shown in (old, new):
            rows += b"".join(b"\xff\xff\xff" if pixel else b"\0\0\0" for pixel in shown) + gap
        width = max(len(old), len(new))
        for a, b in zip(old.ljust(width, b"\1"), new.ljust(width, b"\1")):
            if a != b:
                changed += 1
                rows += b"\xe0\0\0"
            else:
                rows += b"\xff\xff\xff" if b else b"\xc8\xc8\xc8"
    width = before.width + after.width + 16 + max(before.width, after.width)
    path.write_bytes(png(width, height, 8, 2, bytes(rows)))
    return changed


# --- Running the simulator ----------------------------------------------------


def build_simulator() -> None:
    env = os.environ.copy()
    if sys.platform == "darwin":
        env.setdefault("PLATFORMIO_BUILD_FLAGS", "-Wno-c++11-narrowing")  # docs/extras/BUILD-NOTES.md
    subprocess.run(["pio", "run", "-e", ENV_NAME], cwd=ROOT, env=env, check=True)


def build_seeder(work: Path) -> Path:
    generated = work / "generated"
    generated.mkdir()
    for script, table, header in (
        ("generate_pokemon_v2_species.py", "pokemon-kanto-v2.csv", "PokemonSpecies.generated.h"),
        ("generate_pokemon_items.py", "pokemon-items.csv", "PokemonItems.generated.h"),
    ):
        subprocess.run([sys.executable, ROOT / "scripts" / script, "--input", ROOT / "scripts" / "data" / table,
                        "--output", generated / header], check=True, stdout=subprocess.DEVNULL)
    flags = ["-std=c++20", "-O0", f"-I{generated}", *(f"-I{ROOT / path}" for path in SEEDER_INCLUDES),
             *(f"-D{define}" for define in SEEDER_DEFINES)]
    compiler = os.environ.get("CXX", "c++")

    def compile_one(source: str) -> Path:
        target = work / (Path(source).stem + ".o")
        subprocess.run([compiler, *flags, "-c", ROOT / source, "-o", target], check=True)
        return target

    with ThreadPoolExecutor(os.cpu_count() or 1) as pool:
        objects = list(pool.map(compile_one, SEEDER_SOURCES))
    program = work / "extras-screen-save"
    subprocess.run([compiler, *objects, "-o", program], check=True)
    return program


def schedule(tour: Tour, shots: Path, scale: int) -> tuple[str, str, int]:
    """The input script, the screenshot script and when the last one is due."""
    inputs, pictures = [], []
    at = BOOT_MS * scale
    for step in tour.steps:
        if step.startswith("SHOT "):
            at += SHOT_MS * scale
            pictures.append(f"{at}:{shots / step[5:]}.bmp")
            at += 100
        elif step.startswith("SLEEP "):
            inputs.append(f"{at}:SLEEP")
            for index in range(SLEEP_SHOTS * scale):
                pictures.append(f"{at + index * SLEEP_SHOT_MS}:{shots / step[6:]}.{index}.bmp")
            at += SLEEP_SHOTS * scale * SLEEP_SHOT_MS
        else:
            inputs.append(f"{at}:{step}")
            at += STEP_MS * scale
    return ";".join(inputs), ";".join(pictures), at


class SimulatorFailure(Exception):
    """The simulator crashed, hung or logged an error. Never tried again: a crash now and then is still a bug."""


def run_tour(name: str, seeder: Path, scale: int = 1) -> dict[str, Picture]:
    """The tour's pictures. One that was not taken is left out."""
    tour = TOURS[name]
    with tempfile.TemporaryDirectory(prefix=f"extras-screens-{name}-") as folder:
        work = Path(folder)
        save = work / "fs_" / ".crosspoint"
        save.mkdir(parents=True)
        shots = work / "shots"
        shots.mkdir()
        prepare_pokemon_assets(work)
        subprocess.run([seeder, tour.save, save, str(FIXED_TIME)], check=True)
        for copy in tour.copies:
            shutil.copytree(save, work / "fs_" / ".crosspoint-backups" / copy)
        if tour.locked:
            (save / tour.locked).chmod(0o444)
        inputs, pictures, last = schedule(tour, shots, scale)
        env = {key: value for key, value in os.environ.items() if not key.startswith(("CROSSPOINT_", "CROSSINK_"))}
        env |= {
            "CROSSPOINT_SIM_SD": str(work / "fs_"),
            "CROSSPOINT_SIM_INPUT_SCRIPT": f"{inputs};{last + 500}:QUIT",
            "CROSSPOINT_SIM_SCREENSHOTS": pictures,
            "CROSSINK_SIMULATOR_FIXED_TIME": str(FIXED_TIME),
        }
        env.setdefault("SDL_VIDEODRIVER", "dummy")
        env.setdefault("SDL_RENDER_DRIVER", "software")
        log = work / "log.txt"
        sleeps = any(step.startswith("SLEEP ") for step in tour.steps)
        with log.open("wb") as output:
            process = subprocess.Popen([program_path(ENV_NAME)], cwd=work, env=env, stdout=output,
                                       stderr=subprocess.STDOUT)
            try:
                # Asleep, the simulator waits for a wake key, so it is stopped instead.
                process.wait(timeout=last / 1000 + (3 if sleeps else 30))
            except subprocess.TimeoutExpired:
                pass
            finally:
                stopped = process.poll() is None
                if stopped:
                    process.kill()
                    process.wait()
        text = log.read_text(errors="replace")
        OUTPUT.mkdir(parents=True, exist_ok=True)
        log_name = f"{name}.log" if scale == 1 else f"{name}.slow.log"
        (OUTPUT / log_name).write_text(text)
        for pattern in (*CRASH_PATTERNS, *POKEMON_ART_ERROR_PATTERNS):
            if pattern in text:
                raise SimulatorFailure(f"the simulator logged: {pattern} (build/extras-screens/{log_name})")
        if stopped and not sleeps:
            raise SimulatorFailure(f"the simulator hung (build/extras-screens/{log_name})")
        if not stopped and process.returncode != 0:
            raise SimulatorFailure(
                f"the simulator ended with code {process.returncode} (build/extras-screens/{log_name})")
        taken = {}
        for shot in tour.shots():
            path = shots / f"{shot}.bmp"
            if not path.exists():
                after_sleep = text.partition("Entering activity: Sleep")[2]
                saved = re.findall(rf"Saved screenshot: \S*/({re.escape(shot)}\.\d+\.bmp)", after_sleep)
                if not saved:
                    continue
                path = shots / saved[-1]
            taken[shot] = read_bmp(path)
        return taken


# --- Commands -----------------------------------------------------------------


def check(names: list[str], seeder: Path, jobs: int) -> int:
    failed = []

    def compare(name: str) -> dict[str, tuple[Picture | None, str]]:
        """What differs, by picture."""
        wrong: dict[str, tuple[Picture | None, str]] = {}
        for scale in (1, SLOW):
            try:
                taken = run_tour(name, seeder, scale)
            except SimulatorFailure as failure:
                return {shot: (None, str(failure)) for shot in TOURS[name].shots()}
            if scale == SLOW:
                print(f"  retried  {name}, slower: {', '.join(wrong)} differed or was missing")
            wrong = {}
            for shot in TOURS[name].shots():
                golden = GOLDEN / f"{shot}.png"
                if shot not in taken:
                    wrong[shot] = (None, "no picture was taken")
                elif not golden.exists():
                    wrong[shot] = (taken[shot], "has no committed picture; run --update")
                elif read_png(golden) != taken[shot]:
                    wrong[shot] = (taken[shot], "changed")
            if not wrong:
                break
        return wrong

    with ThreadPoolExecutor(jobs) as pool:
        for name, wrong in zip(names, pool.map(compare, names)):
            for shot in TOURS[name].shots():
                if shot not in wrong:
                    print(f"  same     {shot}")
                    continue
                picture, reason = wrong[shot]
                failed.append(shot)
                golden = GOLDEN / f"{shot}.png"
                if picture is not None:
                    write_png(OUTPUT / f"{shot}.new.png", picture)
                    if golden.exists():
                        pixels = write_diff(OUTPUT / f"{shot}.diff.png", read_png(golden), picture)
                        reason += f", {pixels} pixels: build/extras-screens/{shot}.diff.png"
                print(f"  WRONG    {shot}: {reason}")
    if names == list(TOURS):
        known = {shot for tour in TOURS.values() for shot in tour.shots()}
        for path in sorted(GOLDEN.glob("*.png")):
            if path.stem not in known:
                failed.append(path.stem)
                print(f"  WRONG    {path.stem}: no tour takes this picture; run --update")
    if failed:
        print(f"{len(failed)} of the extras screens failed. If a changed picture is meant, run\n"
              "  python3 scripts/extras/screens.py --update\n"
              "and show before and after in the pull request.")
        return 1
    print("Every extras screen matches its committed picture.")
    return 0


def update(names: list[str], seeder: Path, jobs: int) -> int:
    """Takes every picture twice, at two speeds, and only keeps those that agree."""
    runs = [(name, scale) for name in names for scale in (1, SECOND_LOOK)]

    def take(run: tuple[str, int]) -> tuple[dict[str, Picture], str]:
        try:
            return run_tour(run[0], seeder, run[1]), ""
        except SimulatorFailure as failure:
            return {}, str(failure)

    with ThreadPoolExecutor(jobs) as pool:
        results = dict(zip(runs, pool.map(take, runs)))
    GOLDEN.mkdir(parents=True, exist_ok=True)
    failed = 0
    kept = set()
    seen: dict[Picture, str] = {}
    for name in names:
        (first, problem), (second, slow_problem) = results[name, 1], results[name, SECOND_LOOK]
        for shot in TOURS[name].shots():
            golden = GOLDEN / f"{shot}.png"
            kept.add(golden)
            if shot not in first or shot not in second:
                failed += 1
                print(f"  FAILED   {shot}: {problem or slow_problem or 'no picture was taken'}")
            elif first[shot] != second[shot]:
                failed += 1
                write_diff(OUTPUT / f"{shot}.diff.png", first[shot], second[shot])
                print(f"  UNSTABLE {shot}: two runs differ: build/extras-screens/{shot}.diff.png")
            elif first[shot] in seen:
                failed += 1
                print(f"  FAILED   {shot}: the same as {seen[first[shot]]}, so a tap missed")
            elif golden.exists() and read_png(golden) == first[shot]:
                print(f"  same     {shot}")
            else:
                print(f"  {'changed' if golden.exists() else 'new':8} {shot}")
                write_png(golden, first[shot])
            if shot in first:
                seen.setdefault(first[shot], shot)
    if names == list(TOURS):
        for path in set(GOLDEN.glob("*.png")) - kept:
            print(f"  removed  {path.stem}")
            path.unlink()
    return 1 if failed else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="compare with the committed pictures")
    mode.add_argument("--update", action="store_true", help="rewrite the committed pictures")
    parser.add_argument("--no-build", dest="build", action="store_false", help="use the simulator already built")
    parser.add_argument("--only", action="append", choices=sorted(TOURS), help="run this tour only (repeatable)")
    parser.add_argument("--jobs", type=int, default=min(6, os.cpu_count() or 1), help="simulators at a time")
    args = parser.parse_args()
    if args.build:
        build_simulator()
    if not program_path(ENV_NAME).exists():
        print(f"No simulator at {program_path(ENV_NAME)}; run without --no-build", file=sys.stderr)
        return 2
    shutil.rmtree(OUTPUT, ignore_errors=True)
    OUTPUT.mkdir(parents=True)
    started = time.monotonic()
    names = args.only or list(TOURS)
    with tempfile.TemporaryDirectory(prefix="extras-screens-") as folder:
        seeder = build_seeder(Path(folder))
        result = (check if args.check else update)(names, seeder, max(1, args.jobs))
    print(f"{sum(len(TOURS[name].shots()) for name in names)} pictures in {time.monotonic() - started:.0f} s")
    return result


if __name__ == "__main__":
    raise SystemExit(main())
