using System.IO.Ports;
using Avalonia.Controls;
using Avalonia.Threading;
using Bridge.Core;

namespace Bridge.App;

public partial class MainWindow : Window
{
    private SerialLink? _link;
    private BoardClient? _board;
    private List<AccessPoint> _currentAps = new();

    public MainWindow()
    {
        InitializeComponent();
        RefreshPorts();
        RefreshPortsButton.Click += (_, _) => RefreshPorts();
        ConnectButton.Click += (_, _) => ToggleConnect();
        ScanButton.Click += (_, _) => DoScan();
        ConnectWifiButton.Click += (_, _) => DoWifi();
        ForgetButton.Click += (_, _) => DoForget();
        ClearLogButton.Click += (_, _) => LogBox.Text = "";
        ApView.SelectionChanged += (_, _) => {
            int idx = ApView.SelectedIndex;
            if (idx >= 0 && idx < _currentAps.Count) {
                SsidBox.Text = _currentAps[idx].Ssid;
            }
        };
    }

    private void RefreshPorts()
    {
        PortBox.Items.Clear();
        foreach (var p in SerialPort.GetPortNames()) {
            PortBox.Items.Add(p);
        }
        if (PortBox.SelectedItem is null && PortBox.Items.Count > 0) {
            PortBox.SelectedIndex = 0;
        }
    }

    private void ToggleConnect()
    {
        if (_link is { IsOpen: true }) {
            DisconnectUi("已断开");
            return;
        }
        var port = PortBox.SelectedItem as string;
        if (port is null) {
            AppendLog("请先选择一个串口");
            return;
        }
        var link = new SerialLink();
        link.LineReceived += line => Dispatcher.UIThread.Post(() => AppendLog(line));
        link.ErrorOccurred += ex => Dispatcher.UIThread.Post(() => {
            AppendLog("串口错误: " + ex.Message);
            DisconnectUi("连接丢失");
        });
        try {
            link.Open(port);
        } catch (Exception ex) {
            AppendLog($"无法打开 {port}: {ex.Message}");
            return;
        }
        _link = link;
        _board = new BoardClient(link);
        _board.ScanCompleted += aps => Dispatcher.UIThread.Post(() => ShowScanResults(aps));
        ConnectButton.Content = "断开";
        StatusText.Text = $"已连接 ({port})";
        StatusText.Foreground = Avalonia.Media.Brushes.Green;
        AppendLog($"已连接 {port}");
        _board.Status();
    }

    private void DisconnectUi(string status)
    {
        _link?.Close();
        _link = null;
        _board = null;
        ConnectButton.Content = "连接";
        StatusText.Text = status;
        StatusText.Foreground = Avalonia.Media.Brushes.Gray;
        AppendLog(status);
    }

    private void DoScan()
    {
        if (_board is null) {
            AppendLog("请先连接串口");
            return;
        }
        ApView.Items.Clear();
        _currentAps.Clear();
        ScanButton.IsEnabled = false;
        AppendLog("正在扫描...");
        _board.Scan();
    }

    private void ShowScanResults(IReadOnlyList<AccessPoint> aps)
    {
        _currentAps = aps.ToList();
        ApView.Items.Clear();
        foreach (var ap in _currentAps) {
            ApView.Items.Add($"{ap.Ssid}  ({ap.Rssi} dBm, 信道 {ap.Channel})");
        }
        AppendLog($"扫描完成，共 {aps.Count} 个 WiFi");
        ScanButton.IsEnabled = true;
    }

    private void DoWifi()
    {
        if (_board is null) {
            AppendLog("请先连接串口");
            return;
        }
        var ssid = SsidBox.Text?.Trim();
        var pass = PwdInput.Text;
        if (string.IsNullOrEmpty(ssid) || string.IsNullOrEmpty(pass)) {
            AppendLog("请输入 SSID 和密码");
            return;
        }
        AppendLog($"下发 WiFi 配置: {ssid}");
        _board.Wifi(ssid, pass);
        PwdInput.Text = "";
    }

    private void DoForget()
    {
        if (_board is null) {
            AppendLog("请先连接串口");
            return;
        }
        _board.Forget();
    }

    private void AppendLog(string line)
    {
        LogBox.Text += line + "\n";
        LogBox.CaretIndex = LogBox.Text.Length; // scroll to end
    }
}
