namespace Bridge.Core;

public sealed record AccessPoint(string Ssid, int Rssi, int Channel);

/// CTRL-channel protocol on top of SerialLink. Commands match the firmware
/// REPL (main.c handle_line): scan / wifi <ssid> <pass> / forget / status.
public sealed class BoardClient
{
    private readonly SerialLink _link;
    private readonly List<AccessPoint> _scan = new();
    private bool _scanning;

    public event Action<IReadOnlyList<AccessPoint>>? ScanCompleted;
    /// Every board line (board logs, OK/ERR replies, scan results).
    public event Action<string>? LineReceived;

    public BoardClient(SerialLink link)
    {
        _link = link;
        _link.LineReceived += OnLine;
    }

    private void OnLine(string line)
    {
        if (_scanning && line.StartsWith("AP ")) {
            // "AP <ssid> <rssi> <ch>" - SSID may contain spaces, parse from the right.
            var parts = line.Split(' ');
            if (parts.Length >= 4 &&
                int.TryParse(parts[^1], out var ch) &&
                int.TryParse(parts[^2], out var rssi)) {
                var ssid = string.Join(' ', parts[1..^2]);
                if (ssid.Length > 0) {
                    lock (_scan) {
                        _scan.Add(new AccessPoint(ssid, rssi, ch));
                    }
                }
            }
            return;
        }
        if (_scanning && line == "END") {
            _scanning = false;
            lock (_scan) {
                ScanCompleted?.Invoke(_scan.ToArray());
                _scan.Clear();
            }
        }
        LineReceived?.Invoke(line);
    }

    public void Scan()
    {
        lock (_scan) {
            _scan.Clear();
            _scanning = true;
        }
        _link.SendLine("scan");
    }

    public void Wifi(string ssid, string password) => _link.SendLine($"wifi {ssid} {password}");

    public void Forget() => _link.SendLine("forget");

    public void Status() => _link.SendLine("status");
}
