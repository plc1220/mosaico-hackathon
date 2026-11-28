"""Embed the verified MMAP pack's indexed EAFs and playback ranges in the Mac preview."""
import json
import struct
import sys
from pathlib import Path


def write_index(pack_path, output_path):
    pack = pack_path.read_bytes()
    name_length, count = struct.unpack_from("<II", pack, 8)
    entry_size = name_length + 12
    data_start = 32 + count * entry_size
    members = {}
    for index in range(count):
        entry = 32 + entry_size * index
        name = pack[entry:entry + name_length].split(b"\0", 1)[0].decode()
        length, offset = struct.unpack_from("<II", pack, entry + name_length)
        start = data_start + offset
        if pack[start:start + 2] != b"ZZ" or start + 2 + length > len(pack):
            raise ValueError(f"Invalid member {name}")
        members[name] = pack[start + 2:start + 2 + length]

    # Keep binary assets out of C source control and the host filesystem at runtime.
    # Short literal tokens also work on compilers with a per-literal length limit.
    escapes = [f"\\x{value:02x}" for value in range(256)]
    entries = []
    with output_path.open("w", encoding="ascii") as output:
        output.write('#include "host_emote_index.h"\n')
        for index, spec in enumerate(json.loads(members["index.json"])):
            clip = members[spec["file"]]
            output.write(f"_Alignas(4) static const unsigned char clip_{index}[] =\n")
            for pos in range(0, len(clip), 512):
                output.write('"' + "".join(escapes[b] for b in clip[pos:pos + 512]) + '"\n')
            output.write(";\n")
            marks = spec["loop"] + [-1, -1]
            entries.append(
                f'    {{{json.dumps(spec["name"])}, clip_{index}, sizeof(clip_{index}) - 1, '
                f'{marks[0]}, {marks[1]}}},\n'
            )
        output.write("const host_clip_t host_clips[] = {\n" + "".join(entries) + "};\n")
        output.write("const size_t host_clip_count = sizeof(host_clips) / sizeof(host_clips[0]);\n")


if __name__ == "__main__":
    write_index(Path(sys.argv[1]), Path(sys.argv[2]))
