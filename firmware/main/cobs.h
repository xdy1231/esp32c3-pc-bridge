/* COBS (Consistent Overhead Byte Stuffing) codec.
 * Encoding: 0x00 bytes are replaced by distance codes; frames are
 * delimited by a single trailing 0x00.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Returns encoded length (excluding the trailing 0x00 delimiter) or -1 if
 * out_cap is too small. Required out_cap: len + len/254 + 2. */
int cobs_encode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap);

/* `in` is the frame body WITHOUT the trailing 0x00 delimiter.
 * Returns decoded length or -1 on malformed input / insufficient out_cap. */
int cobs_decode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap);
