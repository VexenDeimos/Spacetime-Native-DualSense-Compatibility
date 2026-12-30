"""Read-only compatibility check. Use the author's release ZIP or the original DLL."""
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
from zipfile import ZipFile
import sys
try:
    import pefile
except ImportError:
    sys.exit("Install pefile to run the optional reference check.")
if len(sys.argv)<2:
    sys.exit("python tests/reference.py <original DLL or ZIP> [compiled companion DLL]")
file=Path(sys.argv[1])
if file.suffix.lower()=='.zip':
    with ZipFile(file) as archive:
        path,=[n for n in archive.namelist() if n.replace('\\','/').lower().endswith('/bullettimenative.dll')]
        original=archive.read(path)
else:
    original=file.read_bytes()
def check(expression,message):
    if not expression:
        sys.exit('FAILED: '+message)
def exports(binary):
    return {s.name:s.address for s in binary.DIRECTORY_ENTRY_EXPORT.symbols}
digest=sha256(original).hexdigest()
check(digest=='e6b6053a13bdd5ffebfe6be6d71cedafcbbe62f5faf1f9ed8c637afc1226beae','unrecognized 1.3.0 build')
pe=pefile.PE(data=original)
check(pe.FILE_HEADER.Machine==0x8664 and pe.FILE_HEADER.TimeDateStamp==0x6b22b8cc and pe.OPTIONAL_HEADER.SizeOfImage==0xbd000,'original PE header')
check(exports(pe)[b'SFSEPlugin_Version']==0x78fb0,'original SFSE metadata')
v=pe.get_data(0x78fb0,0x25c)
check(v[8:264].split(b'\0')[0]==b'BulletTimeNative' and unpack_from('<I',v,4)[0]==0x01030000 and unpack_from('<I',v,528)[0]==0x01100f40,'runtime or plugin ID')
slots=[i.address-pe.OPTIONAL_HEADER.ImageBase for mod in pe.DIRECTORY_ENTRY_IMPORT if mod.dll.lower()==b'user32.dll' for i in mod.imports if i.name==b'GetAsyncKeyState']
check(slots==[0x78918],'key import')
for ret in [0x7f09,0x7f4d,0x7f8f,0x7fd2,0x7ff2]:
    op=pe.get_data(ret-6,6)
    check(op[:2]==b'\xff\x15' and ret+unpack_from('<i',op,2)[0]==slots[0],'poll site '+hex(ret))
for loc,op in [(0x8084,b'\x44\x38\x3d'),(0x8096,b'\x88\x05'),(0x80ad,b'\x44\x38\x3d'),(0x822c,b'\x44\x38\x3d')]:
    end=loc+len(op)+4
    ins=pe.get_data(loc,end-loc)
    check(ins.startswith(op) and end+unpack_from('<i',ins,len(op))[0]==0xb3228,'active state offset')
print('PASS  Spacetime active flag: 3 reads and 1 write agree')
print('PASS  Original Spacetime 1.3.0, one toggle and four capture reads')
if len(sys.argv)>2:
    addon=Path(sys.argv[2]).read_bytes()
    pe=pefile.PE(data=addon)
    check(pe.FILE_HEADER.Machine==0x8664 and pe.FILE_HEADER.Characteristics&0x2000,'Windows x64 DLL')
    ex=exports(pe)
    check(set(ex)=={b'SFSEPlugin_Version',b'SFSEPlugin_Load'},'SFSE exports')
    v=pe.get_data(ex[b'SFSEPlugin_Version'],0x25c)
    check(unpack_from('<II',v)==(1,0x01000010),'SFSE version must be v1.0.1')
    check(v[8:264].split(b'\0')[0]==b'Spacetime_DualSenseCompatibility' and unpack_from('<I',v,528)[0]==0x01100f40,'companion version block')
    meta=pe.VS_FIXEDFILEINFO[0]
    check((meta.FileVersionMS,meta.FileVersionLS)==(0x10000,0x10000),'Windows file version')
    check((meta.ProductVersionMS,meta.ProductVersionLS)==(0x10000,0x10000),'Windows product version')
    check(meta.FileFlags==0 and meta.FileType==2,'release DLL flags')
    strings=next(block.StringTable[0].entries for group in pe.FileInfo for block in group if block.Key==b'StringFileInfo')
    check(strings[b'FileVersion']==strings[b'ProductVersion']==b'1.0.1.0','Windows version labels')
    check(strings[b'FileDescription']==b'Spacetime - Native DualSense Compatibility','release description')
    check(b'Spacetime DualSense Compatibility v1.0.1\0' in addon,'startup version')
    print('PASS  SFSE v1.0.1, Windows file/product 1.0.1.0, release flags and startup version')
    imports={i.name for mod in pe.DIRECTORY_ENTRY_IMPORT for i in mod.imports}
    check(not imports.intersection({b'SendInput',b'keybd_event',b'mouse_event',b'HidD_SetOutputReport',b'HidD_SetFeature',b'WritePrivateProfileStringW',b'WritePrivateProfileStringA'}),'unexpected output import')
    for sym in (b'SAD_SetCompanionMuteLedV1',b'SAD_RegisterEdgeActionV1',b'SAD_IsEdgeActionMappedV1',b'SAD_TakeEdgeActionV1',b'SAD_CompanionGameplayBlockV1'):
        check(sym in addon,'missing bridge query')
    check(all(i.dll.lower()!=b'starfielddualsense.dll' for i in pe.DIRECTORY_ENTRY_IMPORT),'hard SAD dependency')
    print('PASS  Companion Windows x64 exports, runtime, version, input constraints')
