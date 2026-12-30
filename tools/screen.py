#!/usr/bin/env python3
"""A screen that moves, for tools/streaming.py. Runs on X11, and needs nothing but libX11.

    tools/screen.py <seconds of moving> <file for what the mouse and keyboard did>

Text scrolls in most of it, 30 times a second. The time is in the first row, as black and white
squares, so whoever has a picture of it knows how old it is. After that it stands still.
"""

import ctypes
import ctypes.util
import random
import sys
import time

WIDTH, HEIGHT = 1280, 720
SQUARE = 40  # Large enough for pictures that were made smaller.
BITS = 24  # Milliseconds, which begin again after more than four hours.
LINE, LETTER = 24, 10
KEY_PRESS, MOTION = 2, 6


def milliseconds() -> int:
    return int(time.monotonic() * 1000) % (1 << BITS)


class Rectangle(ctypes.Structure):
    _fields_ = [("x", ctypes.c_short), ("y", ctypes.c_short),
                ("width", ctypes.c_ushort), ("height", ctypes.c_ushort)]


class Event(ctypes.Structure):
    """XKeyEvent and XMotionEvent, which begin alike, with room for all others."""
    _fields_ = [("type", ctypes.c_int), ("serial", ctypes.c_ulong), ("sent", ctypes.c_int),
                ("display", ctypes.c_void_p), ("window", ctypes.c_ulong), ("root", ctypes.c_ulong),
                ("child", ctypes.c_ulong), ("time", ctypes.c_ulong), ("x", ctypes.c_int),
                ("y", ctypes.c_int), ("rest", ctypes.c_long * 24)]


def main() -> None:
    moves_for, log = float(sys.argv[1]), open(sys.argv[2], "w", buffering=1)
    x11 = ctypes.CDLL(ctypes.util.find_library("X11"))
    for name in ("XOpenDisplay", "XCreateGC"):
        getattr(x11, name).restype = ctypes.c_void_p
    for name in ("XDefaultRootWindow", "XCreateSimpleWindow", "XCreatePixmap"):
        getattr(x11, name).restype = ctypes.c_ulong
    display = ctypes.c_void_p(x11.XOpenDisplay(None))
    root = ctypes.c_ulong(x11.XDefaultRootWindow(display))
    black, white = 0x000000, 0xFFFFFF
    window = ctypes.c_ulong(x11.XCreateSimpleWindow(display, root, 0, 0, WIDTH, HEIGHT, 0, black, white))
    x11.XSelectInput(display, window, ctypes.c_long(1 | 1 << 6))  # Keys that go down, and moves.
    x11.XMapWindow(display, window)
    x11.XSync(display, 0)
    time.sleep(0.2)
    x11.XSetInputFocus(display, window, 1, 0)
    # Drawn somewhere else first, or half of a picture could be seen.
    drawing = ctypes.c_ulong(x11.XCreatePixmap(display, window, WIDTH, HEIGHT, 24))
    pen = ctypes.c_void_p(x11.XCreateGC(display, drawing, 0, None))

    def fill(colour: int, rectangles: list[tuple[int, int, int, int]]) -> None:
        x11.XSetForeground(display, pen, ctypes.c_ulong(colour))
        all_of_them = (Rectangle * len(rectangles))(*rectangles)
        x11.XFillRectangles(display, drawing, pen, all_of_them, len(rectangles))

    random.seed(1)
    # Something like letters, each of a few strokes.
    lines = [[(x * LETTER + 8 + stroke % 3 * 3, stroke // 3 * 5, 2 + stroke % 2 * 4, 3)
              for x in range((WIDTH - 20) // LETTER) if random.random() > 0.17
              for stroke in random.sample(range(9), 4)] for _ in range(60)]
    began, event, picture = time.monotonic(), Event(), 0
    while True:
        while x11.XPending(display):
            x11.XNextEvent(display, ctypes.byref(event))
            now = time.monotonic()
            if event.type == KEY_PRESS:
                letters = ctypes.create_string_buffer(8)
                size = x11.XLookupString(ctypes.byref(event), letters, 8, None, None)
                if size > 0:
                    log.write(f"{now} key {letters.raw[:size].hex()}\n")
            elif event.type == MOTION:
                log.write(f"{now} move {event.x} {event.y}\n")
        if time.monotonic() - began < moves_for:
            fill(white, [(0, 0, WIDTH, HEIGHT)])
            first, down = divmod(picture * 4, LINE)
            for row in range((HEIGHT - SQUARE) // LINE + 2):
                top = SQUARE + 8 + row * LINE - down
                fill(0x202428, [(x, top + y, w, h) for x, y, w, h in lines[(first + row) % len(lines)]
                                if top + y >= SQUARE])
            now = milliseconds()
            fill(black, [(bit * SQUARE, 0, SQUARE, SQUARE) for bit in range(BITS) if now >> bit & 1])
            x11.XCopyArea(display, drawing, window, pen, 0, 0, WIDTH, HEIGHT, 0, 0)
            x11.XFlush(display)
            picture += 1
        time.sleep(max(began + picture / 30 - time.monotonic(), 0.002)
                   if time.monotonic() - began < moves_for else 0.005)


if __name__ == "__main__":
    main()
