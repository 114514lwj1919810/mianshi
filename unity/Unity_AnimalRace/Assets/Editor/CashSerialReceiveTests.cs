using System;
using System.Reflection;
using UnityEngine;

public static class CashSerialReceiveTests
{
    private static void Check(bool ok,string reason) { if(!ok) throw new Exception(reason); }
    public static void Run()
    {
        var root=new GameObject("CashSerialReceiveTest");
        try
        {
            const BindingFlags Flags=BindingFlags.Instance|BindingFlags.NonPublic;
            var serial=root.AddComponent<AndroidSerialService>();
            var display=root.AddComponent<DisplayStateController>();
            typeof(AndroidSerialService).GetMethod("Awake",Flags).Invoke(serial,null);
            var update=typeof(AndroidSerialService).GetMethod("Update",Flags);
            var queue=root.GetComponent<MainThreadMessageQueue>();
            int received=0,expected=0;
            serial.OnLineReceived+=line=>{
                if(received<40) Check(line=="QUEUE:"+received,"Burst must preserve FIFO order");
                else {
                    Check(display.ProcessRawLine(line),"A balance frame must reach the display parser");
                    if(received==40) expected=10;
                    if(received==41) expected=110;
                    if(received==43) expected=10;
                    Check(display.Balance==expected,"Single absolute credit value must apply without increments or replay");
                }
                received++;
            };
            for(int i=0;i<40;i++) serial.OnSerialReceived("QUEUE:"+i);
            serial.OnSerialReceived("BALANCE_UPDATE:seq=1,round=1,credit=10,win=0,delta=0,source=COIN");
            serial.OnSerialReceived("BALANCE_UPDATE:seq=2,round=1,credit=110,win=0,delta=0,source=COIN");
            serial.OnSerialReceived("BALANCE_UPDATE:seq=2,round=1,credit=110,win=0,delta=0,source=COIN");
            serial.OnSerialReceived("BALANCE_UPDATE:seq=3,round=1,credit=10,win=0,delta=0,source=COIN");
            for(int i=0;i<6 && queue.Count>0;i++) update.Invoke(serial,null);
            Check(queue.Count==0 && received==44,"Complete UART burst must be drained");
            Debug.Log("CASH_SERIAL_RECEIVE_TESTS_PASSED FIFO, absolute +10/+100/-100, duplicate replay");
        }
        finally { UnityEngine.Object.DestroyImmediate(root); }
    }
}
