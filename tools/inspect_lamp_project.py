from pathlib import Path
import sqlite3,base64,sys
p=Path(r'E:\WeChat\xwechat_files\wxid_78gscncqv52m22_a581\msg\file\2026-12\彩灯板新.eprj2')
c=sqlite3.connect(p.as_uri()+'?mode=ro',uri=True)
out=Path(__file__).resolve().parents[1]/'lamp-3x3-test'/'reference'
if len(sys.argv)>1:
    c.close();p=Path(sys.argv[1]);c=sqlite3.connect(p.as_uri()+'?mode=ro',uri=True)
    out=Path(__file__).resolve().parents[1]/'display-lamp-test'/'reference'
if len(sys.argv)>2:
    out=Path(sys.argv[2])
out.mkdir(parents=True,exist_ok=True)
print(c.execute('select uuid,branch_uuid from projects').fetchall())
for row in c.execute('select id,project_uuid,branch_uuid,url,image_data from project_images'):
    if row[4]:
        dest=out/f'preview-{row[0]}.webp'
        dest.write_bytes(base64.b64decode(row[4])); print(row[:4],str(dest))
