using UnityEngine;

public sealed partial class SettingsDisplay
{
    private int probabilityPage;
    private string CurrentProbabilityModelLabel {
        get {
            ElevenOutcomeTable table;
            if(Device==null || !Device.HasSettings || !Device.Tables.TryGetValue(Device.CurrentTableId,out table)) return "等待设备概率表";
            return table.Version>=5?"递增方案 V"+table.Version:"旧模型 V"+table.Version;
        }
    }
    public void OpenPrizePreview() { LoadValues(); Open(SettingsPage.Prize,0); }
    public void OpenProbabilityPreview(int page) { LoadValues(); probabilityPage=Mathf.Clamp(page,0,1); Open(SettingsPage.ProbabilityDetails,0); }
    private void DrawPrize()
    {
        string[] names={"动态调整上限","只读概率详情","保存并退出","不保存退出"};
        for(int i=0;i<names.Length;i++) {
            float y=124+i*43;
            DrawColored(new Rect(100,y,235,28),names[i],menuStyle,i==selectedRow?Cyan():Color.white);
            if(i==selectedRow) DrawCursor(72,y);
        }
        DrawColored(new Rect(365,124,175,28),Device!=null && Device.SettingsSchema==8?
            (HostSettingsReadOnly?"跟随主机 " : "")+(draft[33]==0?"关闭":(draft[33]/100)+" 个百分点"):"旧固件只读",smallStyle,Cyan());
        DrawColored(new Rect(65,307,525,24),"倍数选择："+OddsProfiles.Labels[multiplierIndex],smallStyle,Color.white);
        ElevenOutcomeTable table;
        string check=Device!=null && Device.Tables.TryGetValue(Device.CurrentTableId,out table)
            ?CurrentProbabilityModelLabel+"　CRC "+table.Crc.ToString("X8")+" 已校验":"等待设备概率表";
        DrawColored(new Rect(90,337,480,24),check,smallStyle,Color.white);
        DrawColored(new Rect(70,399,530,44),"目标返奖 "+(draft[6]/100)+"%，仅调整后五门单胜。\n依据累计押分、中分和本局押分调整，实际返奖会波动。",smallStyle,Color.yellow);
    }
    private void DrawProbabilityDetails()
    {
        ElevenOutcomeTable table;
        if(Device==null || !Device.Tables.TryGetValue(Device.CurrentTableId,out table)) {
            DrawColored(new Rect(90,170,450,28),"waiting",menuStyle,Color.white); return;
        }
        DrawColored(new Rect(75,92,500,26),"基础概率 / V"+table.Version+(Device.SettingsSchema==8 && Device.Values[33]>0?" / 动态上限 "+(Device.Values[33]/100)+" 个百分点":" / 未动态调整"),smallStyle,Cyan());
        if(probabilityPage==0) {
            for(int i=0;i<11;i++) {
                float y=123+i*21;
                DrawColored(new Rect(75,y,200,23),table.ResultName(i),smallStyle,Color.white);
                DrawColored(new Rect(285,y,120,23),table.Weights[i].ToString(),smallStyle,Color.white);
                DrawColored(new Rect(430,y,120,23),(table.OutcomeProbability(i)*100m).ToString("0.0000")+"%",smallStyle,Cyan());
            }
        } else {
            DrawColored(new Rect(75,124,510,26),"动物          倍率       合计中奖率       单押理论返奖",smallStyle,Cyan());
            for(int i=0;i<6;i++) {
                float y=163+i*29; decimal p=table.Probability(i);
                DrawColored(new Rect(75,y,100,25),AnimalCatalog.GetName(i+1),smallStyle,Color.white);
                DrawColored(new Rect(187,y,85,25),table.ProfileOdds[i].ToString(),smallStyle,Color.white);
                DrawColored(new Rect(290,y,120,25),(p*100).ToString("0.0000")+"%",smallStyle,Color.white);
                decimal rtp=table.SingleReturn(i);
                DrawColored(new Rect(435,y,140,25),(rtp*100).ToString("0.0000")+"%",smallStyle,rtp>1?Color.yellow:Color.white);
            }
        }
        if(table.Version>=5) {
            DrawColored(new Rect(55,355,530,24),table.Version==7?"前 21 局 0.5%，此后每局加 0.4 个百分点，上限 18%":table.Version==6?"前 21 局 0.5%，此后每局加 0.333 个百分点，上限 18%":"组合初始 0.8318%，未出每局加 0.07 个百分点，最高 8%",smallStyle,Color.white);
            DrawColored(new Rect(55,380,530,24),"组合开出后重置，平均约 "+(table.Version==7?"36.5":"38")+" 局一次，不保证必出",smallStyle,Color.white);
        }
        DrawColored(new Rect(75,407,510,24),(probabilityPage+1)+"/2　标称总权重 1,000,000",smallStyle,Cyan());
        DrawColored(new Rect(75,437,510,26),table.Version>=4?"基础表未计动态调整，实际概率和返奖可能不同。":"旧表理论返奖未计狮子彩金。",smallStyle,Color.yellow);
    }
}

