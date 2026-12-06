# The .png images of a pk3 as .tga (same name), into another pk3: for
# quake3's ps2conv, which reads .tga and .jpg only. Usage: png2tga.py IN.pk3 OUT.pk3
import sys, zipfile, io
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
a = zipfile.ZipFile(src)
names = set(n.lower() for n in a.namelist())
n_conv = 0
with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
    for n in a.namelist():
        if not n.lower().endswith('.png'):
            continue
        base = n[:-4]
        if (base + '.tga').lower() in names:
            continue
        im = Image.open(io.BytesIO(a.read(n)))
        im = im.convert('RGBA' if ('A' in im.getbands() or 'transparency' in im.info) else 'RGB')
        b = io.BytesIO()
        im.save(b, 'TGA', rle=False)
        z.writestr(base + '.tga', b.getvalue())
        n_conv += 1
print('converted', n_conv)
