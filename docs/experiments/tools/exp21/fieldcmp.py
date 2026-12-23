import json,sys
d=sys.argv[1]; a=json.load(open(d+'/fields-before.json')); b=json.load(open(d+'/fields-after.json'))
for k in a:
    if k in('getDeviceHealth','getLocalVersion'): continue
    x,y=a[k],b.get(k)
    if k=='getWifiSettings': x={i:x.get(i) for i in('band','connected')}; y={i:(y or {}).get(i) for i in('band','connected')}
    if k=='getTailscaleStatus': x=x.get('backendState'); y=(y or {}).get('backendState')
    if x!=y:
        if isinstance(x,dict) and isinstance(y,dict): print('FIELD CHANGED', k, {i:(x.get(i),y.get(i)) for i in set(x)|set(y) if x.get(i)!=y.get(i)})
        else: print('FIELD CHANGED', k, x, y)
print('after: version', b['getLocalVersion'].get('systemVersion'), 'uptime', b['getDeviceHealth'].get('uptimeSeconds'), 'band', b['getWifiSettings'].get('band'), 'ts', b['getTailscaleStatus'].get('backendState'))
