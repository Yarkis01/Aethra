"""Encodes StartupMovie.gif from the frames drawn by make_logo.ps1.

Pure standard library: reads the 32-bit BMP frames, keeps transparency on a black matte
(the startup screen of the console is black), and writes a looping GIF with LZW compression.

Usage, from the repository root, after make_logo.ps1:
    python tools/forwarder-logo/make_gif.py
"""

import glob
import os
import struct
import sys

FRAMES_DIRECTORY = "build/forwarder-logo"
OUTPUT_PATH = "assets/forwarder/StartupMovie.gif"
FRAME_DELAY_CENTISECONDS = 8
ALPHA_THRESHOLD = 96
TRANSPARENT_INDEX = 0
MAX_CODE_SIZE = 12


def read_bmp(path: str) -> tuple[int, int, list[tuple[int, int, int, int]]]:
    """Reads a 32-bit BMP written by System.Drawing.

    Args:
        path: The path of the BMP.

    Returns:
        The width, the height, and the pixels from the top-left, as (red, green, blue, alpha).
    """
    with open(path, "rb") as handle:
        data = handle.read()

    offset = struct.unpack_from("<I", data, 10)[0]
    width, height = struct.unpack_from("<ii", data, 18)
    bits = struct.unpack_from("<H", data, 28)[0]
    if bits != 32:
        sys.exit(f"{path}: expected 32 bits per pixel, got {bits}")

    # A positive height means the rows go from the bottom up
    rows = range(abs(height) - 1, -1, -1) if height > 0 else range(abs(height))
    pixels = []
    for row in rows:
        start = offset + row * width * 4
        for column in range(width):
            blue, green, red, alpha = data[start + column * 4 : start + column * 4 + 4]
            pixels.append((red, green, blue, alpha))

    return width, abs(height), pixels


def to_indexed(
    pixels: list[tuple[int, int, int, int]], palette: dict[tuple[int, int, int], int]
) -> list[int]:
    """Maps pixels to palette indices, the palette growing as new colors appear.

    Args:
        pixels: The pixels, as (red, green, blue, alpha).
        palette: The colors met so far, by index; index 0 is transparency.

    Returns:
        One index per pixel.
    """
    indices = []
    for red, green, blue, alpha in pixels:
        if alpha < ALPHA_THRESHOLD:
            indices.append(TRANSPARENT_INDEX)
            continue

        # Edges are blended on black, then rounded so that the colors fit in 255 entries
        color = tuple((channel * alpha // 255) & 0xF8 for channel in (red, green, blue))
        if color not in palette:
            if len(palette) >= 255:
                sys.exit("Too many colors for one GIF palette")
            palette[color] = len(palette) + 1
        indices.append(palette[color])

    return indices


def lzw_encode(indices: list[int], minimum_code_size: int) -> bytes:
    """Compresses pixel indices with the LZW variant of GIF.

    Args:
        indices: The palette index of each pixel.
        minimum_code_size: The number of bits of a palette index.

    Returns:
        The compressed data, cut into sub-blocks.
    """
    clear_code = 1 << minimum_code_size
    end_code = clear_code + 1

    output = bytearray()
    bit_buffer = 0
    bit_count = 0

    def emit(code: int, size: int) -> None:
        nonlocal bit_buffer, bit_count
        bit_buffer |= code << bit_count
        bit_count += size
        while bit_count >= 8:
            output.append(bit_buffer & 0xFF)
            bit_buffer >>= 8
            bit_count -= 8

    def reset() -> tuple[dict[tuple[int, ...], int], int, int]:
        table = {(index,): index for index in range(clear_code)}
        return table, end_code + 1, minimum_code_size + 1

    table, next_code, code_size = reset()
    emit(clear_code, code_size)
    current: tuple[int, ...] = ()
    for index in indices:
        candidate = current + (index,)
        if candidate in table:
            current = candidate
            continue

        emit(table[current], code_size)
        if next_code < (1 << MAX_CODE_SIZE):
            table[candidate] = next_code
            next_code += 1
            if next_code > (1 << code_size) and code_size < MAX_CODE_SIZE:
                code_size += 1
        else:
            emit(clear_code, code_size)
            table, next_code, code_size = reset()
        current = (index,)

    if current:
        emit(table[current], code_size)
    emit(end_code, code_size)
    if bit_count > 0:
        output.append(bit_buffer & 0xFF)

    blocks = bytearray()
    for start in range(0, len(output), 255):
        chunk = output[start : start + 255]
        blocks.append(len(chunk))
        blocks += chunk
    blocks.append(0)
    return bytes(blocks)


def main() -> None:
    """Reads every frame and writes the animated GIF."""
    paths = sorted(glob.glob(os.path.join(FRAMES_DIRECTORY, "frame-*.bmp")))
    if not paths:
        sys.exit(f"No frame in {FRAMES_DIRECTORY}: run make_logo.ps1 first")

    palette: dict[tuple[int, int, int], int] = {}
    frames = []
    width = height = 0
    for path in paths:
        width, height, pixels = read_bmp(path)
        frames.append(to_indexed(pixels, palette))

    colors = [(0, 0, 0)] * 256
    for color, index in palette.items():
        colors[index] = color

    gif = bytearray(b"GIF89a")
    # Global palette of 256 colors (size field 7)
    gif += struct.pack("<HHBBB", width, height, 0xF7, TRANSPARENT_INDEX, 0)
    for red, green, blue in colors:
        gif += bytes((red, green, blue))
    # Loops forever
    gif += b"\x21\xFF\x0BNETSCAPE2.0\x03\x01\x00\x00\x00"

    for indices in frames:
        # Each frame replaces the previous one, with index 0 transparent
        gif += struct.pack("<BBBBHBB", 0x21, 0xF9, 4, 0x09, FRAME_DELAY_CENTISECONDS, TRANSPARENT_INDEX, 0)
        gif += struct.pack("<BHHHHB", 0x2C, 0, 0, width, height, 0)
        gif.append(8)
        gif += lzw_encode(indices, 8)
    gif.append(0x3B)

    with open(OUTPUT_PATH, "wb") as handle:
        handle.write(gif)
    print(f"{OUTPUT_PATH}: {len(frames)} frames, {len(palette)} colors, {len(gif)} bytes")


if __name__ == "__main__":
    main()
