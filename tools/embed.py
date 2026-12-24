# files as C arrays: embed.py <out.h> <name>=<file> ...
import sys
with open(sys.argv[1], 'w') as o:
    for a in sys.argv[2:]:
        n, f = a.split('=', 1); b = open(f, 'rb').read() + b'\0'
        o.write('static const unsigned char a_%s[%d] = {' % (n, len(b)))
        o.write(','.join(str(c) for c in b)); o.write('};\n')
