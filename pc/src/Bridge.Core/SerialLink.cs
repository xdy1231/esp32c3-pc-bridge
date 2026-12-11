using System.IO.Ports;
using System.Text;

namespace Bridge.Core;

/// USB CDC link to the board. Mirrors firmware/main/serial_io.c:
///   0x01 + COBS(Ethernet frame) + 0x00  -> NET channel
///   plain text lines (\n or \r ended)   -> CTRL channel / logs
public sealed class SerialLink : IDisposable
{
    public const byte ChannelNet = 0x01;
    private const int MaxFrame = 1536;
    private const int RxChunk = 512;

    private SerialPort? _port;
    private Thread? _rxThread;
    private readonly object _txLock = new();

    /// Decoded Ethernet frame from the NET channel (tunnel; used later).
    public event Action<byte[]>? NetFrameReceived;
    /// One text line from the CTRL channel / board logs (no newline).
    public event Action<string>? LineReceived;
    /// Read-side fatal error (port unplugged etc.).
    public event Action<Exception>? ErrorOccurred;

    public bool IsOpen => _port is { IsOpen: true };

    public void Open(string portName, int baud = 115200)
    {
        if (IsOpen) {
            throw new InvalidOperationException("link already open");
        }
        var p = new SerialPort(portName, baud) {
            ReadTimeout = 500,
            WriteTimeout = 2000,
            Handshake = Handshake.None,
            DtrEnable = true,
            RtsEnable = true,
        };
        p.Open();
        _port = p;
        _rxThread = new Thread(RxLoop) { IsBackground = true, Name = "serial-rx" };
        _rxThread.Start();
    }

    public void Close()
    {
        var p = Interlocked.Exchange(ref _port, null);
        if (p != null) {
            try { p.Close(); } catch { /* already gone */ }
            p.Dispose();
        }
    }

    public void SendNetFrame(ReadOnlySpan<byte> ethernetFrame)
    {
        if (ethernetFrame.Length > MaxFrame) {
            throw new ArgumentOutOfRangeException(nameof(ethernetFrame));
        }
        var enc = Cobs.Encode(ethernetFrame); // includes trailing 0x00
        var buf = new byte[enc.Length + 1];
        buf[0] = ChannelNet;
        enc.CopyTo(buf, 1);
        Write(buf);
    }

    public void SendLine(string text) => Write(Encoding.UTF8.GetBytes(text + "\n"));

    private void Write(byte[] data)
    {
        lock (_txLock) {
            var p = _port;
            if (p is { IsOpen: true }) {
                p.Write(data, 0, data.Length);
            }
        }
    }

    private void RxLoop()
    {
        var chunk = new byte[RxChunk];
        var frame = new byte[MaxFrame];
        var line = new List<byte>();
        int flen = 0;
        bool inFrame = false;

        while (_port is { IsOpen: true }) {
            int n;
            try {
                n = _port.Read(chunk, 0, chunk.Length);
            } catch (Exception ex) {
                if (_port is { IsOpen: true }) {
                    ErrorOccurred?.Invoke(ex);
                }
                return;
            }
            for (int i = 0; i < n; i++) {
                byte b = chunk[i];
                if (b == ChannelNet) {
                    inFrame = true;
                    flen = 0;
                    continue;
                }
                if (inFrame) {
                    if (b == 0x00) {
                        if (flen > 0) {
                            try {
                                var decoded = Cobs.Decode(frame.AsSpan(0, flen));
                                NetFrameReceived?.Invoke(decoded);
                            } catch (Exception ex) {
                                ErrorOccurred?.Invoke(ex);
                            }
                        }
                        inFrame = false;
                    } else if (flen < frame.Length) {
                        frame[flen++] = b;
                    } else {
                        inFrame = false; // oversized frame: drop
                    }
                    continue;
                }
                if (b == (byte)'\n' || b == (byte)'\r') {
                    if (line.Count > 0) {
                        var text = Encoding.UTF8.GetString(line.ToArray());
                        line.Clear();
                        LineReceived?.Invoke(text);
                    }
                } else {
                    line.Add(b);
                }
            }
        }
    }

    public void Dispose() => Close();
}
