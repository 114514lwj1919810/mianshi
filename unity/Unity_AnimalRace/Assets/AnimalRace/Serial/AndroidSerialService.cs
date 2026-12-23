using System;
using System.Globalization;
using UnityEngine;
using Stopwatch = System.Diagnostics.Stopwatch;

[DefaultExecutionOrder(-100)]
public sealed class AndroidSerialService : MonoBehaviour
{
    private const string BridgeClassName = "com.example.serialplugin.UnitySerialBridge";
    private const string ReceiverObjectName = "SerialReceiver";
    private const string ErrorQueuePrefix = "\u0001ERROR:";
#if UNITY_ANDROID && !UNITY_EDITOR
    private static readonly string[] SerialPorts = { "/dev/ttyS0", "/dev/ttyS2" };
    private const float ProbeTimeout = 2.5f;
    private const float PingInterval = 4f;
    private const float LinkTimeout = 12f;
    private readonly GameProtocolParser probeParser = new GameProtocolParser();
    private int nextPort;
    private uint session;
    private string sessionPrefix;
    private float probeDeadline, nextPingAt, lastPingReplyAt;
#endif

    [SerializeField]
    private SerialDebugPanel debugPanel;

    private AndroidJavaClass serialBridge;
    private MainThreadMessageQueue messageQueue;
    private readonly SerialLineBuffer lineBuffer = new SerialLineBuffer();
    private float nextReceiveWarning;

    public event Action<string> OnLineReceived;
    public event Action<string> OnLineSent;
    public event Action<bool> OnConnectionChanged;

    public bool IsOpen { get; private set; }
    public string LastSentText { get; private set; }
    public int SuccessfulSendCount { get; private set; }

    public SerialDebugPanel DebugPanel
    {
        get { return debugPanel; }
        set { debugPanel = value; }
    }

    private void Awake()
    {
        gameObject.name = ReceiverObjectName;

        messageQueue = GetComponent<MainThreadMessageQueue>();
        if (messageQueue == null)
        {
            messageQueue = gameObject.AddComponent<MainThreadMessageQueue>();
        }

        if (debugPanel == null)
        {
            debugPanel = FindObjectOfType<SerialDebugPanel>();
        }

        if (debugPanel != null)
        {
            debugPanel.SerialService = this;
            debugPanel.SetConnectionState(false);
        }
    }

    private void Start()
    {
        OpenSerial();
    }

    private void Update()
    {
        if (messageQueue == null)
        {
            return;
        }

        string queued;
        long queuedAt;
        int processed=0;
        long started=Stopwatch.GetTimestamp();
        long budget=Stopwatch.Frequency*3/1000;
        while (processed<64 && (processed<8 || Stopwatch.GetTimestamp()-started<budget) &&
               messageQueue.TryDequeue(out queued,out queuedAt))
        {
            processed++;
            if (queued.StartsWith(ErrorQueuePrefix, StringComparison.Ordinal))
            {
                HandleSerialFailure(queued.Substring(ErrorQueuePrefix.Length));
                break;
            }

            double ageMs=(Stopwatch.GetTimestamp()-queuedAt)*1000.0/Stopwatch.Frequency;
            if(ageMs>=100 && Time.realtimeSinceStartup>=nextReceiveWarning)
            {
                nextReceiveWarning=Time.realtimeSinceStartup+2f;
                Debug.LogWarning("UART_RX_QUEUE delay_ms="+ageMs.ToString("F0",CultureInfo.InvariantCulture)+
                    " remaining="+messageQueue.Count);
            }
            if(queued.Length>0 && queued.Length<=lineBuffer.MaximumLineLength &&
                queued.IndexOf('\r')<0 && queued.IndexOf('\n')<0)
                DispatchLineOnMainThread(queued);
            else
            {
                lineBuffer.AppendCallbackLine(queued);
                string line;
                while (lineBuffer.TryReadLine(out line)) DispatchLineOnMainThread(line);
            }
        }
#if UNITY_ANDROID && !UNITY_EDITOR
        if (serialBridge == null) return;
        float now = Time.realtimeSinceStartup;
        if ((!IsOpen && now >= probeDeadline) ||
            (IsOpen && now - lastPingReplyAt >= LinkTimeout))
        {
            HandleSerialFailure("No GD32 reply on " + ActivePort);
            OpenSerial();
        }
#endif
    }

    public string ActivePort { get; private set; }

    public bool OpenSerial()
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        if (serialBridge != null)
        {
            return IsOpen;
        }

        try
        {
            serialBridge = new AndroidJavaClass(BridgeClassName);
            serialBridge.CallStatic(
                "configureUnityReceiver",
                ReceiverObjectName,
                "OnSerialReceived",
                "OnSerialError");
            serialBridge.CallStatic("checkUsbApkUpdate");
            ActivePort = SerialPorts[nextPort];
            nextPort = (nextPort + 1) % SerialPorts.Length;
            string token = (++session).ToString(CultureInfo.InvariantCulture);
            sessionPrefix = token + ":";
            probeDeadline = Time.realtimeSinceStartup + ProbeTimeout;
            bool opened = serialBridge.CallStatic<bool>("openSerial", ActivePort, token);

            if (!opened || !serialBridge.CallStatic<bool>("sendText",
                "UNITY_READY:app=" + ProtocolValidation.ApplicationName +
                ",version=" + ProtocolValidation.ApplicationVersion +
                ",protocol=" + ProtocolValidation.ProtocolVersion + "\r\n"))
            {
                HandleSerialFailure("Probe failed on " + ActivePort);
            }

            return IsOpen;
        }
        catch (Exception exception)
        {
            SetConnectionState(false);
            AddError("Open exception: " + exception.Message);
            Debug.LogException(exception);
            CloseSerial();
            return false;
        }
#else
        SetConnectionState(false);
        Debug.Log("AndroidSerialService: editor mode, serial port remains closed.");
        return false;
#endif
    }

    public bool SendText(string text)
    {
        if (string.IsNullOrEmpty(text))
        {
            AddError("Refused to send an empty line");
            return false;
        }

        if (debugPanel != null)
        {
            debugPanel.AddTx(text);
        }

#if UNITY_ANDROID && !UNITY_EDITOR
        if (serialBridge == null || !IsOpen)
        {
            AddError("Send failed: serial port is closed");
            return false;
        }

        try
        {
            bool success = serialBridge.CallStatic<bool>("sendText", text);
            if (!success)
            {
                AddError("sendText returned false: " + text);
            }
            else
            {
                RecordSuccessfulSend(text);
            }

            return success;
        }
        catch (Exception exception)
        {
            AddError("Send exception: " + exception.Message);
            Debug.LogException(exception);
            return false;
        }
#else
        Debug.Log("AndroidSerialService editor TX: " + text);
        RecordSuccessfulSend(text);
        return true;
#endif
    }

    public void OnSerialReceived(string rawLine)
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        if (sessionPrefix == null || rawLine == null ||
            !rawLine.StartsWith(sessionPrefix, StringComparison.Ordinal)) return;
        rawLine = rawLine.Substring(sessionPrefix.Length);
#endif
        if (messageQueue != null)
        {
            messageQueue.Enqueue(rawLine ?? string.Empty);
        }
    }

    public void OnSerialError(string message)
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        if (sessionPrefix == null || message == null ||
            !message.StartsWith(sessionPrefix, StringComparison.Ordinal)) return;
        message = message.Substring(sessionPrefix.Length);
#endif
        if (messageQueue != null)
        {
            messageQueue.Enqueue(ErrorQueuePrefix + (message ?? "Unknown serial error"));
        }
    }

    private void DispatchLineOnMainThread(string line)
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        if(IsOpen) {
            ProtocolMessage incoming; string parseError;
            bool valid=probeParser.TryParse(line,out incoming,out parseError);
            if(!valid && line.StartsWith("N:",StringComparison.Ordinal)) valid=new NetworkRaceState().Process(line);
            if(valid) lastPingReplyAt=Time.realtimeSinceStartup;
        }
        if (IsOpen && string.Equals(line, "PING_TEST", StringComparison.Ordinal))
        {
            lastPingReplyAt = Time.realtimeSinceStartup;
            return;
        }
        if (!IsOpen)
        {
            ProtocolMessage message;
            string error;
            if (!probeParser.TryParse(line, out message, out error) ||
                message.Command != ProtocolCommand.FullState) return;
            lastPingReplyAt = Time.realtimeSinceStartup;
            nextPingAt = lastPingReplyAt + PingInterval;
            Debug.Log("AndroidSerialService: GD32 handshake on " + ActivePort);
            SetConnectionState(true);
        }
#endif
        if (debugPanel != null)
        {
            debugPanel.AddRx(line);
        }

        if(Debug.isDebugBuild) Debug.Log("AndroidSerialService RX: " + line);
        Action<string> handler = OnLineReceived;
        if (handler != null)
        {
            handler(line);
        }
    }

    public void CloseSerial()
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        sessionPrefix = null;
        if (serialBridge != null)
        {
            try
            {
                serialBridge.CallStatic("closeSerial");
            }
            catch (Exception exception)
            {
                AddError("Close exception: " + exception.Message);
                Debug.LogException(exception);
            }
        }
#endif

        SetConnectionState(false);
        ActivePort = null;
        lineBuffer.Clear();
        if (messageQueue != null) messageQueue.Clear();
        DisposeBridge();
    }

    private void SetConnectionState(bool isOpen)
    {
        bool changed = IsOpen != isOpen;
        IsOpen = isOpen;

        if (debugPanel != null)
        {
            debugPanel.SetConnectionState(isOpen);
        }

        if (changed)
        {
            Action<bool> handler = OnConnectionChanged;
            if (handler != null)
            {
                handler(isOpen);
            }
        }
    }

    private void RecordSuccessfulSend(string text)
    {
        LastSentText = text;
        SuccessfulSendCount++;

        Action<string> handler = OnLineSent;
        if (handler != null)
        {
            handler(text);
        }
    }

    private void AddError(string message)
    {
        Debug.LogError("AndroidSerialService: " + message);

        if (debugPanel != null)
        {
            debugPanel.AddError(message);
        }
    }

    private void HandleSerialFailure(string message)
    {
        AddError(message);
        lineBuffer.Clear();
        if (messageQueue != null)
        {
            messageQueue.Clear();
        }
        CloseSerial();
    }

    private void DisposeBridge()
    {
        if (serialBridge != null)
        {
            serialBridge.Dispose();
            serialBridge = null;
        }
    }

    private void OnApplicationQuit()
    {
        CloseSerial();
    }

    private void OnDestroy()
    {
        CloseSerial();
    }
}
