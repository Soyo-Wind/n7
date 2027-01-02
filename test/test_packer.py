import random
import struct
import unittest
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from script.pack_nov import (
    CAP_V2,
    CAP_V3,
    CAP_V4,
    HEADER_SIZE,
    NOV_PATCH_IMAGE_CHUNK_SIZE,
    build_function_block_payload,
)


def make_image(seed, shared_function=None, function_offset=13):
    rng = random.Random(seed)
    code = bytearray(rng.getrandbits(8) for _ in range(1024))
    symbols = {}
    if shared_function is not None:
        code[function_offset : function_offset + len(shared_function)] = shared_function
        symbols["same_function"] = (
            HEADER_SIZE + function_offset,
            len(shared_function),
            ".text",
        )
    return bytes(code), symbols


def compact_chunk_payload_size(images):
    chunks = set()
    map_count = 0
    for _, _, code, _, _ in images:
        for offset in range(0, len(code), NOV_PATCH_IMAGE_CHUNK_SIZE):
            chunks.add(code[offset : offset + NOV_PATCH_IMAGE_CHUNK_SIZE])
            map_count += 1
    return len(images) * 10 + map_count * 2 + sum(len(chunk) for chunk in chunks)


class FunctionBlockPackingTests(unittest.TestCase):
    def setUp(self):
        function = bytes(range(200)) * 2
        images = [
            make_image(1, function),
            make_image(2, function),
            make_image(3, bytes(reversed(function))),
        ]
        self.images = [
            (caps, name, code, 0, symbols)
            for (caps, name), (code, symbols) in zip(
                ((CAP_V2, "v2"), (CAP_V3, "v3"), (CAP_V4, "v4")),
                images,
            )
        ]

    def test_identical_function_blocks_round_trip_and_save_space(self):
        payload = build_function_block_payload(self.images)
        self.assertIsNotNone(payload)
        entries, maps, shared_code, shared_function_count = payload
        self.assertEqual(shared_function_count, 1)
        self.assertLess(
            len(entries) + len(maps) + len(shared_code),
            compact_chunk_payload_size(self.images),
        )

        shared_function_offsets = []
        for image_index, (_, _, code, _, _) in enumerate(self.images):
            caps, code_size, _, block_count, map_offset = struct.unpack_from(
                "<HHHHH", entries, image_index * 10
            )
            self.assertEqual(code_size, len(code))
            output = bytearray()
            block_offset = map_offset * 4
            for block_index in range(block_count):
                block_size, data_offset = struct.unpack_from(
                    "<HH", maps, block_offset + block_index * 4
                )
                output.extend(shared_code[data_offset : data_offset + block_size])
                if len(output) - block_size == 13 and block_size == 400:
                    shared_function_offsets.append(data_offset)
            self.assertEqual(bytes(output), code)

        self.assertEqual(shared_function_offsets[0], shared_function_offsets[1])
        self.assertNotEqual(shared_function_offsets[0], shared_function_offsets[2])

    def test_different_function_bytes_are_not_shared(self):
        different = list(self.images)
        code = bytearray(different[1][2])
        code[13] ^= 0xFF
        symbols = dict(different[1][4])
        different[1] = (
            different[1][0],
            different[1][1],
            bytes(code),
            different[1][3],
            symbols,
        )
        payload = build_function_block_payload(different)
        self.assertIsNotNone(payload)
        self.assertEqual(payload[3], 0)

    def test_same_function_at_different_offsets_is_not_shared(self):
        function = bytes(range(200)) * 2
        different_offset = []
        for (caps, name), seed, offset in zip(
            ((CAP_V2, "v2"), (CAP_V3, "v3"), (CAP_V4, "v4")),
            (4, 5, 6),
            (13, 21, 29),
        ):
            code, symbols = make_image(seed, function, function_offset=offset)
            different_offset.append((caps, name, code, 0, symbols))
        payload = build_function_block_payload(different_offset)
        self.assertIsNotNone(payload)
        self.assertEqual(payload[3], 0)


if __name__ == "__main__":
    unittest.main()
