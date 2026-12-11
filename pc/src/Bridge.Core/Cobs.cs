namespace Bridge.Core;

/// COBS codec, byte-for-byte mirror of firmware/main/cobs.c (verified against
/// the firmware decoder with a 5000-case fuzz). Decode takes the frame body
/// WITHOUT the trailing 0x00; Encode appends the 0x00 delimiter.
public static class Cobs
{
    public static byte[] Encode(ReadOnlySpan<byte> payload)
    {
        int cap = payload.Length + payload.Length / 254 + 3; // body + delimiter
        var buf = new byte[cap];
        int codePos = 0;
        int d = 1; // out[0] reserved for the first code byte
        byte code = 1;

        foreach (byte c in payload) {
            if (c != 0) {
                buf[d++] = c;
                code++;
                if (code == 255) { // 254 data bytes: close this group
                    buf[codePos] = 255;
                    code = 1;
                    codePos = d;
                    d++;
                }
            } else {
                buf[codePos] = code;
                code = 1;
                codePos = d;
                d++;
            }
        }
        buf[codePos] = code;
        buf[d++] = 0; // frame delimiter
        return buf[..d];
    }

    public static byte[] Decode(ReadOnlySpan<byte> body)
    {
        var outBuf = new byte[body.Length + 1];
        int s = 0, d = 0;
        while (s < body.Length) {
            byte code = body[s++];
            if (code == 0) {
                throw new InvalidDataException("COBS delimiter inside frame body");
            }
            if (code > 1) {
                if (s + (code - 1) > body.Length) {
                    throw new InvalidDataException("COBS frame truncated");
                }
                body.Slice(s, code - 1).CopyTo(outBuf.AsSpan(d));
                d += code - 1;
                s += code - 1;
            }
            // Virtual zero between groups; code 255 means the run continues.
            if (s < body.Length && code != 255) {
                if (d >= outBuf.Length) {
                    throw new InvalidDataException("COBS output overflow");
                }
                outBuf[d++] = 0;
            }
        }
        return outBuf[..d];
    }
}
