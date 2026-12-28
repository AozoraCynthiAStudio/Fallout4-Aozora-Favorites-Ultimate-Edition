"""Package 1.1.0 from local build products and checked-in runtime assets."""
import csv, hashlib, io, json, re, subprocess, tempfile, zlib
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
root=Path(__file__).resolve().parents[1]
version='1.1.0'
name='Aozora Favorites Ultimate Edition'
dest=root/'package'/'formal'/version
en,cn=[(root/f'translations/AozoraFavorites_{suffix}.txt').read_bytes() for suffix in ('en','cn')]
def table(data):
    assert data.startswith(b'\xff\xfe') and data.endswith(b'\n\x00')
    rows=[line.split('\t') for line in data.decode('utf-16').splitlines()]
    assert len(rows)==len(dict(rows))==63
    return dict(rows)
eng,chs=table(en),table(cn)
assert eng.keys()==chs.keys() and eng['$AOZORA_MCM_TITLE']==name
dll='F4SE/Plugins/AozoraFavoritesSWF.dll'
ini='MCM/Settings/AozoraFavorites.ini'
lang='Interface/Translations/AozoraFavorites_en.txt'
core={'AozoraFavorites.esp':(root/'Data/AozoraFavorites.esp').read_bytes(),lang:en}
for script in ('AozoraMenuNative.pex','AozoraMenuRun.pex'):
    core['Scripts/'+script]=(root/'assets/runtime/Scripts'/script).read_bytes()
for config in ('config.json','keybinds.json'):
    path='MCM/Config/AozoraFavorites/'+config
    core[path]=(root/'mcm'/path).read_bytes()
for texture in (root/'assets/runtime/Textures/Interface/AozoraFavorites').glob('*.dds'):
    core['Textures/Interface/AozoraFavorites/'+texture.name]=texture.read_bytes()
mark='Interface/AozoraPipboyMarks.swf'
core[mark]=(root/'build/AozoraPipboyMarks.swf').read_bytes()
core[dll]=(root/'src/native/build/windows/x64/release/AozoraFavoritesSWF.dll').read_bytes()
panel='Interface/AozoraFavoritesMenu.swf'
core[panel]=(root/'build/AozoraFavoritesMenu.swf').read_bytes()
core[ini]=(root/'mcm'/ini).read_bytes()
assert all(t in zlib.decompress(core[panel][8:]) for t in (b'ApplyFusionIcon',b'makeFallUIIcon',b'FallbackIconFactory',b'drawFusion'))
assert b'iIconMode=2 ' in core[ini]
payload=zlib.decompress(core[mark][8:])
assert all(tag in payload for tag in [b'shield32',b'aozoraFusionBadge32',b'aozoraShield27',b'AozoraShield',b'tryFront',b'FavIcon_mc',b'maskHeart',b'front='])
assert len(core)==63 and sum(k.endswith('.dds') for k in core)==53
binary=core[dll]
assert b'1.1.0 standalone' in binary and core[lang]==en
assert all(t in binary for t in (b'FUSIONHUD_GetApi',b'FIS_CONFIG',b'ApplyFusionIcon',b'@itemrender@fusionframework@@'))
def keys(data): return set(re.findall(r'\$AOZORA_[A-Z0-9_]+',data))
mcm=set()
for k,v in core.items():
    if k.endswith('.json'):
        assert json.loads(v)['modName']=='AozoraFavorites'
        mcm.update(keys(v.decode()))
swf=keys(zlib.decompress(core['Interface/AozoraFavoritesMenu.swf'][8:]).decode('latin1'))
hud=keys((root/'src/native/src/FavoriteStore.cpp').read_text(encoding='utf8'))
assert all(tag in binary for tag in (b'F4SEPlugin_Load',b'F4SEPlugin_Query',b'F4SEPlugin_Version',b'FAVORITES_TABLE',b'SHORTCUT_PASS',b'bShowUpdateNotifications',b'GROUP_SAVE',b'STICK_NAV'))
assert not re.search(rb'1\.1\.0-Test[0-9]+|TEST[0-9]+_TABLE',binary)
assert name.encode('utf-16le') in binary and b'1\x00.\x001\x00.\x000\x00.\x000\x00' in binary
assert len(hud)==7 and all(k.encode('utf-16le') in binary for k in hud)
assert not (swf|mcm|hud)-eng.keys()
ref=io.StringIO()
w=csv.writer(ref)
w.writerow(['Key','English','简体中文','Context','1.1.0'])
for k,v in eng.items():
    area='MCM' if k in mcm else 'HUD' if k in hud else 'Sidebar' if k in swf else 'Reserved'
    w.writerow([k,v,chs[k],area,''])
kit={k:(root/'tools/translation-kit'/k).read_bytes() for k in ('README.md','Language-Guide.md','check.cjs')}
assert b'63 keys' in kit['README.md'] and b'Test' not in kit['README.md'].splitlines()[1]
kit.update({'AozoraFavorites_en.txt':en,'Key-Reference.csv':ref.getvalue().encode('utf-8-sig')})
def verify(p,files):
    with ZipFile(p) as z:
        assert z.testzip() is None and len(z.namelist())==len(files)
        assert {f:z.read(f) for f in z.namelist()}==files
with tempfile.TemporaryDirectory() as tmp:
    d=Path(tmp)
    for k,v in kit.items(): (d/k).write_bytes(v)
    def check(*args,ok=True):
        run=subprocess.run(['node','check.cjs',*args],cwd=d,capture_output=True)
        assert (run.returncode==0)==ok,run.stderr
    check('en','AozoraFavorites_en.txt')
    source=str(root/'translations/AozoraFavorites_cn.txt')
    check('en',source,'chs.zip')
    check('en',source,'chs.zip',ok=False)
    verify(d/'chs.zip',{lang:cn})
    check('de',source,'dual.zip')
    verify(d/'dual.zip',{lang:cn,lang.replace('_en','_de'):cn})
    lines=cn.decode('utf-16').splitlines()
    for bad in (lines[:-1],lines+lines[:1],lines+['$AOZORA_BAD\tX'],lines[:-1]+['$AOZORA_HUD_INVALID\t'],lines+['bad']):
        (d/'invalid.txt').write_text('\n'.join(bad),encoding='utf-8')
        check('en','invalid.txt',ok=False)
    dest.mkdir(exist_ok=True,parents=True)
    for suffix,files in [('EN MO2',core),('CHS Patch MO2',{lang:cn}),('Translation Kit',kit)]:
        p=dest/f'{name} {version} {suffix}.zip'
        if not p.exists():
            if suffix.startswith('CHS'):
                with p.open('xb') as out: out.write((d/'chs.zip').read_bytes())
            else:
                with ZipFile(p,'x',ZIP_DEFLATED) as z:
                    for k,v in files.items(): z.writestr(k,v)
        verify(p,files)
        print(p.name,len(files),hashlib.sha256(p.read_bytes()).hexdigest())
print('Verified UI references:',len(mcm),len(swf),len(hud),'Reserved:',eng.keys()-(mcm|swf|hud))

files=sorted(dest.glob('*.zip'))
assert len(files)==3
(dest/'SHA256SUMS.txt').write_bytes(''.join(hashlib.sha256(f.read_bytes()).hexdigest()+'  '+f.name+'\n' for f in files).encode())
print('Verified EN, CHS and Translation Kit')
