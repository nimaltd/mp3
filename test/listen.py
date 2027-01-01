#!/usr/bin/env python3
"""
Hear on your PC what the decoder makes of a song.

Usage:
    python test/listen.py                       pick the song in a window
    python test/listen.py song.mp3              or name it
    python test/listen.py song.mp3 60 6 3 0 0 4
                                                and set the volume, 0 to 100, and the five
                                                bands of the equalizer, -12 to 12 each

The song itself is only read. What the decoder makes of it goes to test/build/listen.wav,
and is opened in your player.
"""

import os
import shutil
import subprocess
import sys
from pathlib import Path

TEST = Path(__file__).resolve().parent
BUILD = TEST / "build"


def pick():
    """Ask for a song in a window. None when it is closed."""
    import tkinter
    from tkinter import filedialog

    root = tkinter.Tk()
    root.withdraw()
    root.attributes("-topmost", True)
    name = filedialog.askopenfilename(title="Pick a song", filetypes=[("MP3", "*.mp3")])
    root.destroy()
    return Path(name) if name else None


def build():
    """Build the program that decodes. Quick when it is there already."""
    generator = ["-G", "Ninja"] if shutil.which("ninja") else []
    for command in (["cmake", "-S", str(TEST), "-B", str(BUILD), *generator],
                    ["cmake", "--build", str(BUILD), "--target", "mp3_to_wav"]):
        done = subprocess.run(command, capture_output=True, text=True)
        if done.returncode != 0:
            print(done.stdout + done.stderr)
            return None
    return next((p for p in BUILD.rglob("mp3_to_wav*") if p.name in ("mp3_to_wav", "mp3_to_wav.exe")),
                None)


def main():
    # Numbers alone are the volume and the bands of a song that is still to be picked.
    args = sys.argv[1:]
    named = bool(args) and not args[0].lstrip("-").isdigit()
    song = Path(args.pop(0)) if named else pick()

    if song is None:
        print("No song was picked.")
        return 1
    if not song.is_file():
        print(f"There is no such file: {song}")
        return 1

    program = build()
    if program is None:
        print("The decoder could not be built.")
        return 1

    # A copy with a plain name: a C program on Windows cannot open every name there is.
    copy = BUILD / "listen.mp3"
    wav = BUILD / "listen.wav"
    shutil.copyfile(song, copy)
    if subprocess.run([str(program), str(copy), str(wav), *args]).returncode != 0:
        print("The WAV could not be made. Is it still open in your player?")
        return 1

    print(f"Now playing: {wav}")
    if sys.platform == "win32":
        os.startfile(wav)
    else:
        subprocess.run(["open" if sys.platform == "darwin" else "xdg-open", str(wav)])
    return 0


if __name__ == "__main__":
    sys.exit(main())
