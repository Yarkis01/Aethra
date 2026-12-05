"""Builds test.bfsar, a tiny sound archive for the reader tests.

The archive holds two sounds, each made of one wave stored in a wave archive:
- SeGameIconFocus: 3200 samples of a 440 Hz sine in PCM16, at 32000 Hz.
- SeGameIconLimit: 140 samples in DSP-ADPCM, with zero coefficients, so that each
  sample is its nibble times the scale of the frame.

Only the parts the reader needs are written: it is not a complete BFSAR.
Usage: python make_test_bfsar.py <output path>
"""

import math
import struct
import sys

NAMES = ["SeGameIconFocus", "SeGameIconLimit"]
SAMPLE_RATE = 32000
SINE_SAMPLE_COUNT = 3200
ADPCM_FRAME = bytes([0x02, 0x12, 0x34, 0x56, 0x7F, 0x89, 0xAB, 0xCD])
ADPCM_FRAME_COUNT = 10

FORMAT_PCM16 = 1
FORMAT_DSP_ADPCM = 2
SOUND_TYPE = 1
WAVE_ARCHIVE_TYPE = 5


def pad(data: bytes, alignment: int = 0x20) -> bytes:
    """Pads data with zeros up to a multiple of the alignment.

    Args:
        data: The data to pad.
        alignment: The multiple to reach.

    Returns:
        The padded data.
    """
    return data + b"\0" * (-len(data) % alignment)


def ref(kind: int, offset: int) -> bytes:
    """Builds a reference: a type id and an offset.

    Args:
        kind: The type id of the referenced data.
        offset: The offset of the data, relative to a base that depends on the type.

    Returns:
        The 8 bytes of the reference.
    """
    return struct.pack("<HHI", kind, 0, offset)


def sized_ref(kind: int, offset: int, size: int) -> bytes:
    """Builds a reference followed by the size of the referenced data.

    Args:
        kind: The type id of the referenced data.
        offset: The offset of the data.
        size: The size of the data, in bytes.

    Returns:
        The 12 bytes of the reference.
    """
    return struct.pack("<HHII", kind, 0, offset, size)


def container(magic: bytes, sections: list[tuple[int, bytes, bytes]]) -> bytes:
    """Builds a file made of a header and sections, as every format of the archive is.

    Args:
        magic: The 4 letters of the file format.
        sections: The (type id, 4 letters, body) of each section.

    Returns:
        The bytes of the file.
    """
    header_size = 0x14 + len(sections) * 12
    header_size += -header_size % 0x20
    blobs = []
    offset = header_size
    refs = b""
    for kind, section_magic, body in sections:
        blob = pad(section_magic + struct.pack("<I", 8 + len(body)) + body)
        refs += sized_ref(kind, offset, len(blob))
        blobs.append(blob)
        offset += len(blob)

    header = magic + struct.pack(
        "<HHIIH2x", 0xFEFF, header_size, 0x00020000, offset, len(sections)
    )
    return pad(header + refs) + b"".join(blobs)


def table(kind: int, entries: list[bytes]) -> bytes:
    """Builds a table: a count, references to the entries, then the entries.

    Args:
        kind: The type id of the entries.
        entries: The bytes of each entry.

    Returns:
        The bytes of the table, offsets relative to its start.
    """
    head = 4 + 8 * len(entries)
    out = struct.pack("<I", len(entries))
    body = b""
    for entry in entries:
        out += ref(kind, head + len(body))
        body += pad(entry, 4)

    return out + body


def make_wave(
    wave_format: int,
    samples: bytes,
    sample_count: int,
    coefficients: list[int] | None = None,
) -> bytes:
    """Builds a mono FWAV file whose samples start right at the data block.

    Args:
        wave_format: The format of the samples.
        samples: The encoded samples.
        sample_count: The number of samples.
        coefficients: The 16 DSP-ADPCM coefficients, None for PCM.

    Returns:
        The bytes of the file.
    """
    info = struct.pack("<BB2xIII4x", wave_format, 0, SAMPLE_RATE, 0, sample_count)
    channel = ref(0x1F00, 0) + ref(0x0300 if coefficients else 0, 16)
    if coefficients:
        # Coefficients, then the header and history of the start and of the loop
        channel += struct.pack("<16h", *coefficients) + struct.pack("<Hhh", 0, 0, 0) * 2

    channel_table = struct.pack("<I", 1) + ref(0x7100, 12) + channel
    return container(
        b"FWAV", [(0x7000, b"INFO", info + channel_table), (0x7001, b"DATA", samples)]
    )


def make_wave_archive() -> bytes:
    """Builds the FWAR holding the two waves.

    Returns:
        The bytes of the file.
    """
    sine = [
        int(8000 * math.sin(2 * math.pi * 440 * index / SAMPLE_RATE))
        for index in range(SINE_SAMPLE_COUNT)
    ]
    pcm_wave = make_wave(
        FORMAT_PCM16, struct.pack(f"<{len(sine)}h", *sine), len(sine)
    )
    adpcm_wave = make_wave(
        FORMAT_DSP_ADPCM,
        ADPCM_FRAME * ADPCM_FRAME_COUNT,
        14 * ADPCM_FRAME_COUNT,
        coefficients=[0] * 16,
    )

    files = pad(pcm_wave) + adpcm_wave
    file_table = (
        struct.pack("<I", 2)
        + sized_ref(0x1F00, 0, len(pcm_wave))
        + sized_ref(0x1F00, len(pad(pcm_wave)), len(adpcm_wave))
    )
    return container(
        b"FWAR",
        [(0x6800, b"INFO", file_table), (0x6801, b"FILE", pad(b"", 0x20) + files)],
    )


def make_wave_sound_data() -> bytes:
    """Builds the FWSD that tells which wave each sound plays.

    Returns:
        The bytes of the file.
    """
    wave_archive_id = (WAVE_ARCHIVE_TYPE << 24) | 0
    # Count, then the (wave archive id, wave index) of each wave
    wave_ids = struct.pack("<I", 2)
    wave_ids += struct.pack("<II", wave_archive_id, 0)
    wave_ids += struct.pack("<II", wave_archive_id, 1)

    def sound_data(wave_id_index: int) -> bytes:
        note_table = (
            struct.pack("<I", 1) + ref(0x4902, 12) + struct.pack("<II", wave_id_index, 0)
        )
        return ref(0x4901, 0) + ref(0, 0) + ref(0x0101, 24) + note_table

    sound_data_table = table(0x4900, [sound_data(0), sound_data(1)])
    refs_size = 16
    info = (
        ref(0x0100, refs_size)
        + ref(0x0101, refs_size + len(pad(wave_ids, 4)))
        + pad(wave_ids, 4)
        + sound_data_table
    )
    return container(b"FWSD", [(0x6800, b"INFO", info)])


def make_strings() -> bytes:
    """Builds the STRG section body: the names and the tree that finds them.

    Returns:
        The bytes of the section body.
    """
    strings = [name.encode() + b"\0" for name in NAMES]
    string_table = struct.pack("<I", len(strings))
    head = 4 + 12 * len(strings)
    body = b""
    for string in strings:
        string_table += sized_ref(0x1F01, head + len(body), len(string))
        body += string
    string_table += body

    # The root tests bit 84 ('F' or 'L' at index 10): left is Focus, right is Limit
    tree = struct.pack("<II", 0, 3)
    tree += struct.pack("<HHIIII", 0, 84, 1, 2, 0xFFFFFFFF, 0xFFFFFFFF)
    tree += struct.pack("<HHIIII", 1, 0, 0xFFFFFFFF, 0xFFFFFFFF, 0, SOUND_TYPE << 24)
    tree += struct.pack(
        "<HHIIII", 1, 0, 0xFFFFFFFF, 0xFFFFFFFF, 1, (SOUND_TYPE << 24) | 1
    )
    return ref(0x2400, 16) + ref(0x2401, 16 + len(pad(string_table, 4))) + pad(
        string_table, 4
    ) + tree


def make_info(file_offsets: list[int], file_sizes: list[int]) -> bytes:
    """Builds the INFO section body: sounds, wave archives, groups and files.

    Args:
        file_offsets: The offset of each file in the FILE section.
        file_sizes: The size of each file.

    Returns:
        The bytes of the section body.
    """

    def sound_entry(sound_index: int) -> bytes:
        return (
            struct.pack("<IIBB2x", 0, 0, 127, 0)
            + ref(0x2202, 24)
            + struct.pack("<I", 0)
            + struct.pack("<III", sound_index, 1, 0)
        )

    sound_table = table(0x2200, [sound_entry(0), sound_entry(1)])
    wave_archive_table = table(0x2207, [struct.pack("<IB3xI", 1, 0, 0)])
    group_table = struct.pack("<I", 0)
    file_table = table(
        0x220A,
        [
            ref(0x220C, 8) + sized_ref(0x1F00, offset, size)
            for offset, size in zip(file_offsets, file_sizes)
        ],
    )

    parts = [sound_table, wave_archive_table, group_table, file_table]
    kinds = [0x2100, 0x2103, 0x2105, 0x2106]
    head = 8 * len(parts)
    refs = b""
    body = b""
    for kind, part in zip(kinds, parts):
        refs += ref(kind, head + len(body))
        body += pad(part, 4)

    return refs + body


def main() -> None:
    """Writes the archive to the path given on the command line."""
    wave_sound_data = make_wave_sound_data()
    wave_archive = make_wave_archive()
    files = pad(wave_sound_data) + wave_archive
    offsets = [0, len(pad(wave_sound_data))]
    sizes = [len(wave_sound_data), len(wave_archive)]

    archive = container(
        b"FSAR",
        [
            (0x2000, b"STRG", make_strings()),
            (0x2001, b"INFO", make_info(offsets, sizes)),
            (0x2002, b"FILE", files),
        ],
    )
    with open(sys.argv[1], "wb") as handle:
        handle.write(archive)


if __name__ == "__main__":
    main()
