import pathlib, json, plistlib, re
root=pathlib.Path(__file__).resolve().parents[1]
s=(root/'zygisk_probe/jni/audi_vc_metadata.h').read_text()
f=json.loads((root/'tests/fixtures/audi_vc.json').read_text())
for name in ('display','panel'):
 body=re.search(r'uint8_t '+name+r'\[\] = \{(.*?)\};',s,re.S)[1]
 p=plistlib.loads(bytes(int(x,16) for x in re.findall(r'0x([0-9a-f]{2})',body)))
 assert p==f[name]
 assert (p['widthPixels'],p['heightPixels'])==(1440,542)
 assert p['initialVideoStreams'][0]['uuid']==f['display']['uuid']==p['uid']
assert f['display']['maxFPS']==30 and f['display']['type']==111
assert len(f['display']['viewAreas'])==3
for a in f['display']['viewAreas']:
 q=a['safeArea']
 assert 0<=q['originXPixels']<q['originXPixels']+q['widthPixels']<=1440
 assert 0<=q['originYPixels']<q['originYPixels']+q['heightPixels']<=542
print('PASS: actual embedded binary plists match Audi display and panel schemas')
