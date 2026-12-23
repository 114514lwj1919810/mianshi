using UnityEngine;

public sealed partial class SettingsDisplay
{
    private readonly int[] audioDraft=new int[4];
    private static readonly string[] AudioNames={"总音量","背景音乐","人声播报","游戏音效","恢复默认","保存并退出","不保存退出"};
    private uint audioDraftRevision,audioSaveRequest;
    private bool audioDirty,audioAccepted;
    private SettingsPage audioReturnPage;
    private int audioReturnRow;
    private float audioNextReadAt;
    private void RequestAudioSnapshot()
    {
        if(Device==null || Device.Send==null) { deviceStatus="设备未连接，无法读取音量"; return; }
        if(!Device.HasAudio) deviceStatus="未收到有效音量V帧，请重新读取";
        else if(!Device.AudioStorageReady) deviceStatus="设备音量存储未就绪（storage=0），请重试读取";
        else deviceStatus="音量参数已就绪";
        if(Time.realtimeSinceStartup<audioNextReadAt) return;
        audioNextReadAt=Time.realtimeSinceStartup+1f;
        if(!Device.Send("VGET")) deviceStatus="音量读取请求未发送，等待设备连接";
    }
    private void OpenAudio()
    {
        audioReturnPage=currentPage; audioReturnRow=selectedRow; audioDirty=audioAccepted=false;
        LoadAudio(); Open(SettingsPage.Audio,0);
        RequestAudioSnapshot();
    }
    private void LoadAudio()
    {
        if(Device==null || !Device.HasAudio) return;
        System.Array.Copy(Device.AudioVolumes,audioDraft,4); audioDraftRevision=Device.AudioRevision;
    }
    private void AudioDeviceSettings()
    {
        if(currentPage!=SettingsPage.Audio) return;
        if(audioAccepted) {
            for(int i=0;i<4;i++) if(Device.AudioVolumes[i]!=audioDraft[i]) return;
            audioAccepted=audioDirty=false; audioSaveRequest=0;
            deviceStatus="音量已保存"; Open(audioReturnPage,audioReturnRow); return;
        }
        if(!audioDirty || HostSettingsReadOnly) LoadAudio();
        if(audioSaveRequest==0) deviceStatus=Device.AudioStorageReady?"音量参数已就绪":"设备音量存储未就绪（storage=0），请重试读取";
    }
    private bool AudioDeviceResult(uint id,string status)
    {
        if(id==0 || id!=audioSaveRequest) return false;
        audioSaveRequest=0;
        if(status=="OK") { audioAccepted=true; AudioDeviceSettings(); }
        else { audioAccepted=false; deviceStatus=MachineSettingsClient.Translate(status); }
        return true;
    }
    private void AdjustAudio(int direction)
    {
        if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
        if(Device==null || !Device.HasAudio || audioSaveRequest!=0 || selectedRow>=4) return;
        audioDraft[selectedRow]=Mathf.Clamp(audioDraft[selectedRow]+(direction<0?-5:5),0,100); audioDirty=true;
    }
    private void ConfirmAudio()
    {
        if(audioSaveRequest!=0) return;
        if(selectedRow==6) { Open(audioReturnPage,audioReturnRow); return; }
        if(HostSettingsReadOnly) { deviceStatus="跟随主机，只读"; return; }
        if(selectedRow==4) { int[] defaults={100,30,70,70}; System.Array.Copy(defaults,audioDraft,4); audioDirty=true; }
        if(selectedRow!=5) return;
        if(Device==null || !Device.HasAudio || !Device.AudioStorageReady) { RequestAudioSnapshot(); return; }
        audioAccepted=false; audioSaveRequest=Device.ApplyAudio(audioDraft,audioDraftRevision);
        deviceStatus=audioSaveRequest==0?Device.Error:"正在保存音量";
    }
    private void DrawAudio()
    {
        for(int i=0;i<AudioNames.Length;i++) {
            float y=124+i*30; bool selected=i==selectedRow;
            if(selected) DrawCursor(77,y);
            DrawColored(new Rect(115,y,250,24),AudioNames[i],smallStyle,selected?Cyan():Color.white);
            if(i<4) {
                string value=Device!=null && Device.HasAudio?audioDraft[i]+"%":"--";
                DrawColored(new Rect(405,y,150,24),value,smallStyle,HostSettingsReadOnly?Color.gray:selected?Cyan():Color.white);
                if(selected && !HostSettingsReadOnly) {
                    DrawArrow(new Rect(382,y+3,8,14),leftArrowTexture); DrawArrow(new Rect(546,y+3,8,14),rightArrowTexture);
                }
            }
        }
    }
}
