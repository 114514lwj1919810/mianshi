using System.Collections.Generic;
using System.Diagnostics;
using UnityEngine;

public sealed class MainThreadMessageQueue : MonoBehaviour
{
    private struct Entry
    {
        public string Message;
        public long QueuedAt;
    }
    private readonly Queue<Entry> pending = new Queue<Entry>();

    public int Count
    {
        get
        {
            lock (pending)
            {
                return pending.Count;
            }
        }
    }

    public void Enqueue(string message)
    {
        lock (pending)
        {
            pending.Enqueue(new Entry { Message = message ?? string.Empty, QueuedAt = Stopwatch.GetTimestamp() });
        }
    }

    public bool TryDequeue(out string message)
    {
        long queuedAt;
        return TryDequeue(out message, out queuedAt);
    }

    public bool TryDequeue(out string message, out long queuedAt)
    {
        lock (pending)
        {
            if (pending.Count == 0)
            {
                message = null;
                queuedAt = 0;
                return false;
            }
            Entry entry = pending.Dequeue();
            message = entry.Message;
            queuedAt = entry.QueuedAt;
            return true;
        }
    }

    public void Clear()
    {
        lock (pending)
        {
            pending.Clear();
        }
    }
}
