# Make profile 0 archives with a local chain. OpenSSL signs the prologue,
# Python computes the MACs from the last cluster back to the root.
import hashlib
import hmac
from pathlib import Path
import struct
import subprocess
import sys
import zlib


def openssl(*args, data=b''):
    return subprocess.check_output([sys.argv[1]] + list(args), input=data)


def cert(name, issuer=None, uid=None, marker=True):
    ca = uid is None
    curve = 'secp384r1' if ca else 'prime256v1'
    subject = '/CN=' + name + ('' if ca else '/UID=' + uid)
    openssl('ecparam', '-name', curve, '-genkey', '-out', name + '.key')
    openssl('req', '-new', '-key', name + '.key', '-subj', subject,
            '-out', name + '.csr')
    ext = ('basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign'
           if ca else 'basicConstraints=critical,CA:FALSE\n'
           'keyUsage=critical,digitalSignature')
    if not ca and marker:
        ext += '\n1.2.840.113635.100.19.1.1.1.5=ASN1:NULL'
    Path('ext').write_text(ext + '\n')
    args = (['-CA', issuer + '.pem', '-CAkey', issuer + '.key']
            if issuer else ['-signkey', name + '.key'])
    openssl('x509', '-req', '-sha384', '-in', name + '.csr', '-extfile',
            'ext', '-set_serial', '42', '-days', '300' if ca else '10',
            '-out', name + '.pem', *args)
    return openssl('x509', '-in', name + '.pem', '-outform', 'der')


def u32(n):
    return struct.pack('<I', n)


def digest(key, data):
    return hmac.new(key, data, hashlib.sha256).digest()


def derive(key, info, salt=b''):
    return digest(digest(salt, key), info + b'\x01')


def mac(key, data, extra=b''):
    return digest(key, extra + data + struct.pack('<Q', len(extra)))


def archive(name, bad_root=False):
    key, salt = bytes(range(32)), bytes(range(32, 64))
    public = openssl('pkey', '-in', name + '.key', '-pubout',
                     '-outform', 'der')[-65:]
    main = derive(key, b'AEA_AMK' + u32(0) + public, salt)
    auth = b'com.apple.ias.signature.certificate-chain\x00'
    for who in (name, 'issuer', 'anchor'):
        auth += Path(who + '.pem').read_bytes()
    auth = u32(len(auth) + 4) + auth
    prefix = b'AEA1' + u32(0) + u32(len(auth)) + auth
    payload = b''
    following = b'?' * 32
    for c, parts in [(1, [b'end']), (0, [bytes(range(64)), b'b' * 64])]:
        ck = derive(main, b'AEA_CK' + u32(c))
        table, data, macs = b'', b'', following
        for slot, raw in enumerate(parts):
            stored = min(raw, zlib.compress(raw), key=len)
            table += u32(len(raw)) + u32(len(stored))
            table += hashlib.sha256(raw).digest()
            macs += mac(derive(ck, b'AEA_SK' + u32(slot)), stored)
            data += stored
        table = table.ljust(80, b'\0')
        macs = macs.ljust(96, b'\0')
        following = mac(derive(ck, b'AEA_CHEK'), table, macs)
        payload = table + macs + data + payload
    size = len(prefix) + 304 + len(payload)
    root = struct.pack('<QQII', 131, size, 64, 2) + b'z\x02' + bytes(22)
    check = mac(derive(main, b'AEA_RHEK'), root, following + auth)
    tail = key + salt + (bytes(32) if bad_root else check) + root + following
    sig = openssl('dgst', '-sha256', '-sign', name + '.key',
                  data=prefix + bytes(128) + tail)
    return prefix + sig.ljust(128, b'\0') + tail + payload


Path('anchor.der').write_bytes(cert('anchor'))
print(hashlib.sha256(cert('issuer', 'anchor')).hexdigest(), end='')
group = 'identity:idms.group.13554492'
for name in ['valid', 'wrong-group', 'no-marker']:
    cert(name, 'issuer', 'other' if name == 'wrong-group' else group,
         name != 'no-marker')
    Path(name + '.aea').write_bytes(archive(name))
Path('bad-root.aea').write_bytes(archive('valid', bad_root=True))
