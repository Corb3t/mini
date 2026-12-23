import json,sys,re,datetime as dt
d=sys.argv[1]; e=json.load(open(d+'/eval.json'))
import subprocess
ocr=subprocess.run(['tesseract',d+'/post-count.png','-','--psm','7'],capture_output=True,text=True).stdout.strip()
reasons=[]
if e['reboots']>0: print('STOP reboot during soak'); sys.exit()
for v in e['validity']:
    if v!='viewer-reconnected': reasons.append(v)
if not e['freshBootOk']: reasons.append('not-fresh-boot uptimeFirst=%s'%e['uptimeFirst'])
if e['tokensMoved']: reasons.append('token-used '+json.dumps(e['tokensMoved']))
m=re.search(r'n=(\S+)\s+frames=(\d+)',ocr)
if not m or not re.match(r'25[0@oO]',m.group(1)):
    print('LOOK post OCR unreadable or not n=250: %r'%ocr); sys.exit()
t0=dt.datetime.fromisoformat(e['reloadAt'].replace('Z','+00:00')); t1=dt.datetime.fromisoformat(e['postAt'].replace('Z','+00:00'))
rate=int(m.group(2))/(t1-t0).total_seconds()
if not (29.30<=rate<=30.50): print('LOOK page rate %.3f from OCR %r (check by eye)'%(rate,ocr)); sys.exit()
json.dump({'ocr':ocr,'pageRate':rate},open(d+'/page.json','w'))
print(('UNUSED '+'; '.join(reasons)) if reasons else 'COUNTED rate=%.3f'%rate)
