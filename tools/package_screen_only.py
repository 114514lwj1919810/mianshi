from pathlib import Path
import hashlib
import json
import zipfile

root=Path(__file__).resolve().parents[1]
source=root/'finall-boom/screen-test'
target=root/'打包/爆破玩家_串口屏工程_20261214.zip'
if target.exists():
    raise FileExistsError(target)
files=[source/'抽奖画面_15图.HMI',source/'抽奖画面_15图.tft']
readme='''爆破玩家 串口屏界面工程

1. 编辑文件：抽奖画面_15图.HMI，使用淘晶驰USART HMI软件打开。
2. 屏幕下载文件：抽奖画面_15图.tft。HMI是编辑工程，TFT用于下载进屏幕。
3. 共15张图片：9个人物图片，加数字1～6占位图片。
4. 当前游戏中数字1、2、3分别表示3币、5币、10币；数字4～6保留。
5. 运行通信参数为512000波特率、8N1，下载速度可在下载工具中单独选择。
6. 接线：主板TX接屏幕RX，主板RX接屏幕TX，GND共地。
7. 屏幕滚动和停奖由配套主板程序控制；本包仅含屏幕界面，不含主板固件。
8. 修改图片时，保留原reel0～reel8控件及图片编号；新增数字资源ID为9～14。
   替换图片请保持原编号和480×480尺寸，改完重新编译并下载TFT。
9. 工程为现有配套版本，使用前核对软件中设备型号与实物屏幕型号一致。

打包日期：2026年12月14日
来源：finall-boom/screen-test。未重新编译或更改屏幕工程。
'''
manifest=[{'file':p.name,'size':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p in files]
target.parent.mkdir(exist_ok=True)
with zipfile.ZipFile(target,'x',compression=zipfile.ZIP_DEFLATED) as z:
    for p in files:z.write(p,'爆破玩家串口屏工程/'+p.name)
    z.writestr('爆破玩家串口屏工程/使用说明.txt',readme.encode('utf-8-sig'))
    z.writestr('爆破玩家串口屏工程/文件校验.json',json.dumps(manifest,ensure_ascii=False,indent=2).encode('utf-8'))
with zipfile.ZipFile(target) as z:
    assert z.testzip() is None
    for p,m in zip(files,manifest):
        assert hashlib.sha256(z.read('爆破玩家串口屏工程/'+p.name)).hexdigest()==m['sha256']
print(target)
print('Bytes:',target.stat().st_size,'Verified: HMI + TFT + instructions + checksums')
