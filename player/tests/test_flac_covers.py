"""Native and text-encoded FLAC pictures. Uses the generated decoder test signal."""
from base64 import b64encode, encodebytes
from io import BytesIO
from pathlib import Path
import struct
import subprocess
import tempfile
from PIL import Image

def block(t, payload):
    return bytes([t]) + len(payload).to_bytes(3,'big') + payload

def packed(raw, kind=3, mime=b'image/jpeg', desc=b''):
    return (struct.pack('>II',kind,len(mime))+mime+len(desc).to_bytes(4,'big')+desc+
            struct.pack('>IIIII',231,215,24,0,len(raw))+raw)

def comment(field):
    return (struct.pack('<I',2)+b'FT'+struct.pack('<II',1,len(field))+field)

def picture(mode, color, **settings):
    buf=BytesIO()
    Image.new('RGB',(231,215),color).save(buf,format=mode,**settings)
    return buf.getvalue()

def examples():
    red=picture('JPEG',(216,42,21),progressive=True)
    blue=picture('PNG',(10,36,220))
    back=packed(blue,4,b'image/png')
    front=packed(red)
    link=packed(b'https://invalid.invalid/image',3,b'-->')
    bad=packed(b'not artwork')
    other=packed(blue,3,b'image/png')
    yield 'jpeg', [(6,front)], b'', 0
    yield 'png', [(6,other)], b'', 2
    yield 'front', [(6,back),(6,front),(6,link),(6,bad)], b'', 0
    yield 'link', [(6,link),(6,back)], b'', 2
    yield 'invalid-size', [(6,front[:-24]),(6,back)], b'', 2
    yield 'bad-description',[(6,front[:18]+b'\xff'*4+front[22:]),(6,back)], b'', 2
    yield 'prefix', [(6,front)], b'ID3\x04\x00\x00\0\0\0\x04test', 0
    yield 'large-description', [(6,packed(red,desc=b'a'*2048))], b'', 0
    yield 'vcomment', [(4,comment(b'METADATA_BLOCK_PICTURE='+b64encode(front)))], b'', 0
    yield 'vcomment-lines', [(4,comment(b'metadata_block_picture='+encodebytes(other)))], b'', 2
    yield 'coverart', [(4,comment(b'COVERART='+b64encode(blue).rstrip(b'=')))], b'', 2
    yield 'two-kinds',[(4,comment(b'COVERART='+b64encode(blue))),(6,front)], b'', 0
    yield 'bad-base64',[(4,comment(b'COVERART=--***')), (6,back)], b'', 2

def cases(base):
    pos=4
    while True:
        last=base[pos]&128
        pos+=4+int.from_bytes(base[pos+1:pos+4],'big')
        if last:break
    assert base[:5]==b'fLaC\0'
    stream=base[4:42]
    for name, blocks, prefix, channel in examples():
        yield name,(prefix+b'fLaC'+stream+
            b''.join(block(t | (128 if i+1==len(blocks) else 0),b)
                     for i,(t,b) in enumerate(blocks))+base[pos:]),channel

def check():
    root=Path(__file__).resolve().parent/'build'
    base=(root/'media/f16_44k.flac').read_bytes()
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        result=Path(tmp)/'result.bin'
        for i,(name,data,channel) in enumerate(cases(base),1):
            path=Path(tmp)/(name+'.flac')
            path.write_bytes(data)
            log=subprocess.check_output([root/'decode_file','art',path,result])
            assert b'decoded=1' in log, (name,log)
            rgb=struct.unpack_from('<H',result.read_bytes(),(96*48+48)*2)[0]
            assert (rgb>>(5*channel))&31>20, (name,rgb,log)
            if name=='prefix':
                reference=Path(tmp)/'reference.bin'
                for action in [('raw',),('seek','8071','3300'),('exact','24637','5000')]:
                    subprocess.check_output([root/'decode_file',action[0],root/'media/f16_44k.flac',*action[1:],reference])
                    subprocess.check_output([root/'decode_file',action[0],path,*action[1:],result])
                    assert reference.stat().st_size>0 and reference.read_bytes()==result.read_bytes(),action
    print(f'FLAC covers PASS: {i} cases with front priority, progressive, PNG, ID3, Base64 and malformed blocks')

if __name__=='__main__':
    check()
