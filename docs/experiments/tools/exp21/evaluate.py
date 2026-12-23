import json,sys,datetime as dt
d=sys.argv[1]; s=json.load(open(d+'/log/summary.json')); st=s['state']
r=json.load(open(d+'/reload-tokens.json')); p=json.load(open(d+'/post-tokens.json'))
a={t['name']:t['lastUsedAt'] for t in st['apiTokensStart']}; b={t['name']:t['lastUsedAt'] for t in st['apiTokensEnd']}
moved={k:(a[k],b[k]) for k in a if a[k]!=b.get(k)}
v=s['viewer'] or {}
out={'validity':s['validity'],'reboots':s['reboots'],'uptimeFirst':s['uptimeFirst'],'freshBootOk':(s['uptimeFirst'] or 9999)<=600,
 'pollErrors':s['devicePollErrors'],'deltas':{k:s['deltas'][k] for k in('accessUnitsNoSlot','rtpRetransmits','disconnects','linkRefreshFailures')},
 'stackMin':s['peerTaskStackHighWatermarkMin'],'rssi':s['rssiDbm'],'channels':s['channels'],'hdmi':s.get('hdmi'),
 'viewer':{k:v.get(k) for k in('decodedFpsMean','framesDecoded','reconnects','maxNoDecodeGapSec','openGapAtEndSec','viewerStopped')},
 'tokensMoved':moved,'antigravityUsed':'anti-gravity' in moved,'reloadAt':r.get('reloadAt'),'postAt':p['at'],
 'tailscaleEnd':st['tailscaleEnd'].get('backendState'),'version':st['versionEnd'].get('systemVersion')}
json.dump(out,open(d+'/eval.json','w'),indent=1); print(json.dumps(out))
