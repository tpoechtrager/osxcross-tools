#!/usr/bin/env python3
# Checks the code signatures of a Mach-O file or a disk image (UDIF)
# independently of codesign's C++ code and prints what it found, one line
# per value:
#
#   <architecture>.<key>=<value>          0.dataoff=33792
#   <architecture>.cd<n>.<key>=<value>    0.cd0.identifier=com.example
#   <architecture>.error=<text>           for each problem
#
# Lists are joined with ",". The exit status is 1 if there is a problem.
#
#   csverify.py FILE [--info INFO.plist] [--resources CodeResources]
#               [--cms-out FILE] [--cd-out FILE]
#
# --cms-out and --cd-out write the CMS signature and the first
# CodeDirectory of the first architecture, for "openssl cms -verify".
#
# For each architecture it checks that LC_CODE_SIGNATURE is the last thing
# in the file and in __LINKEDIT, that the code limit is the offset of the
# signature, every page hash, and the hashes of the special slots: the
# blobs in the signature, the embedded or given Info.plist and the given
# CodeResources. It also encodes the XML entitlements as DER by itself and
# compares them with slot 7. The layouts follow cs_blobs.h and loader.h.
#
# A disk image has one "architecture", 0. Its signature is the SuperBlob
# that the offset and the length at bytes 296 and 304 of the trailer (the
# last 512 bytes) point to, right before the trailer. Special slot 6 binds
# the trailer with the length 0; 0.identification is its SHA-1.
# Python 3.4 or later, standard library only.

import argparse
import hashlib
import plistlib
import struct
import sys

HASH = {1: ("sha1", 20), 2: ("sha256", 32), 3: ("sha256", 20),
        4: ("sha384", 48)}


def digest(hash_type, data):
    name, size = HASH[hash_type]
    return hashlib.new(name, data).digest()[:size]


def der(tag, content):
    n = len(content)
    if n < 0x80:
        length = bytes([n])
    else:
        b = n.to_bytes((n.bit_length() + 7) // 8, "big")
        length = bytes([0x80 | len(b)]) + b
    return bytes([tag]) + length + content


def der_value(value):
    if isinstance(value, bool):
        return der(0x01, b"\xff" if value else b"\x00")
    if isinstance(value, int):
        n = (value.bit_length() + 8) // 8
        return der(0x02, value.to_bytes(max(n, 1), "big", signed=True))
    if isinstance(value, str):
        return der(0x0C, value.encode())
    if isinstance(value, list):
        return der(0x30, b"".join(der_value(v) for v in value))
    if isinstance(value, dict):
        items = sorted(value.items(), key=lambda kv: kv[0].encode())
        return der(0xB0, b"".join(der(0x30, der(0x0C, k.encode()) +
                                          der_value(v)) for k, v in items))
    raise ValueError("type %r cannot be encoded" % type(value))


def der_entitlements(xml):
    return der(0x70, der(0x02, b"\x01") + der_value(plistlib.loads(xml)))


def check_slice(data, args):
    out = {"errors": []}
    errors = out["errors"]
    # A PowerPC file is big-endian: its magic reads as 0xFEEDFACE or
    # 0xFEEDFACF in the byte order of the file.
    magic = struct.unpack_from("<I", data)[0]
    E = "<"
    if magic not in (0xFEEDFACE, 0xFEEDFACF):
        E = ">"
        magic = struct.unpack_from(">I", data)[0]
    is64 = magic == 0xFEEDFACF
    cputype, cpusubtype, filetype, ncmds, sizeofcmds = struct.unpack_from(
        E + "iIIII", data, 4)
    out["cputype"] = cputype & 0xFFFFFFFF
    out["cpusubtype"] = cpusubtype & 0xFFFFFF
    pos = 32 if is64 else 28
    sig = None
    segments = []
    info = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from(E + "II", data, pos)
        if cmd in (0x19, 0x1):
            if cmd == 0x19:
                name, vmaddr, vmsize, fileoff, filesize, _, _, nsects, _ = \
                    struct.unpack_from(E + "16sQQQQiiII", data, pos + 8)
                sect, ssize = 72, 80
            else:
                name, vmaddr, vmsize, fileoff, filesize, _, _, nsects, _ = \
                    struct.unpack_from(E + "16sIIIIiiII", data, pos + 8)
                sect, ssize = 56, 68
            name = name.rstrip(b"\0").decode()
            segments.append((name, fileoff, filesize, vmsize))
            for i in range(nsects):
                s = pos + sect + i * ssize
                sname = data[s:s + 16].rstrip(b"\0").decode()
                if cmd == 0x19:
                    _, ssz, soff = struct.unpack_from(E + "QQI", data, s + 32)
                else:
                    _, ssz, soff = struct.unpack_from(E + "III", data, s + 32)
                if name == "__TEXT" and sname == "__info_plist":
                    info = data[soff:soff + ssz]
        elif cmd == 0x1D:
            sig = struct.unpack_from(E + "II", data, pos + 8)
        pos += size
    if sig is None:
        errors.append("no LC_CODE_SIGNATURE")
        return out
    dataoff, datasize = sig
    out["dataoff"] = dataoff
    out["datasize"] = datasize
    if dataoff + datasize != len(data):
        errors.append("the signature is not at the end of the file")
    linkedit = [s for s in segments if s[0] == "__LINKEDIT"]
    if not linkedit or linkedit[0][1] + linkedit[0][2] != len(data):
        errors.append("__LINKEDIT does not end at the end of the file")
    elif linkedit[0][3] < linkedit[0][2]:
        errors.append("__LINKEDIT is smaller in memory than in the file")
    text = [s for s in segments if s[0] == "__TEXT"]
    if info is None and args.info:
        info = open(args.info, "rb").read()
    check_signature(data, dataoff, datasize, out, args, info=info, text=text)
    return out


def check_image(data, args):
    out = {"errors": []}
    errors = out["errors"]
    trailer = len(data) - 512
    dataoff, datasize = struct.unpack_from(">QQ", data, trailer + 296)
    out["dataoff"] = dataoff
    out["datasize"] = datasize
    if not datasize:
        errors.append("the trailer has no signature")
        return out
    if dataoff + datasize != trailer:
        errors.append("the signature does not end at the trailer")
    rep = bytearray(data[trailer:])
    rep[304:312] = bytes(8)
    rep = bytes(rep)
    out["identification"] = hashlib.sha1(rep).hexdigest()
    check_signature(data, dataoff, datasize, out, args, rep=rep)
    return out


def check_signature(data, dataoff, datasize, out, args, info=None, text=(),
                    rep=None):
    errors = out["errors"]
    sb = data[dataoff:dataoff + datasize]
    m, length, count = struct.unpack_from(">III", sb)
    if m != 0xFADE0CC0:
        errors.append("no SuperBlob")
        return
    out["superblob_size"] = length
    blobs = {}
    order = []
    for i in range(count):
        slot, off = struct.unpack_from(">II", sb, 12 + 8 * i)
        bm, bl = struct.unpack_from(">II", sb, off)
        blobs[slot] = sb[off:off + bl]
        order.append(slot)
    out["slots"] = order
    resources = open(args.resources, "rb").read() if args.resources else None

    directories = []
    for slot in [0] + list(range(0x1000, 0x1005)):
        if slot not in blobs:
            continue
        cd = blobs[slot]
        (_, cdlen, version, flags, hash_off, ident_off, nspecial, ncode,
         limit, hash_size, hash_type, platform, page) = struct.unpack_from(
             ">IIIIIIIIIBBBB", cd)
        d = {"slot": slot, "length": cdlen, "version": version,
             "flags": flags,
             "hash_type": hash_type, "page_size": 1 << page if page else 0,
             "nspecial": nspecial, "ncode": ncode, "code_limit": limit,
             "platform": platform}
        d["identifier"] = cd[ident_off:cd.index(b"\0", ident_off)].decode()
        if version >= 0x20200:
            team_off = struct.unpack_from(">I", cd, 48)[0]
            if team_off:
                d["team"] = cd[team_off:cd.index(b"\0", team_off)].decode()
        if version >= 0x20400:
            d["exec_seg"] = list(struct.unpack_from(">QQQ", cd, 64))
            if text and d["exec_seg"][:2] != [text[0][1], text[0][2]]:
                errors.append("execSeg is not __TEXT")
        if version >= 0x20500:
            d["runtime"] = struct.unpack_from(">I", cd, 88)[0]
        d["cdhash"] = digest(hash_type, cd)[:20].hex()
        d["cdhash_full"] = digest(hash_type, cd).hex()
        d["sha256"] = hashlib.sha256(cd).hexdigest()
        if limit != dataoff:
            errors.append("code limit %d is not the signature offset" % limit)
        size = d["page_size"] or limit
        expected = (limit + size - 1) // size
        if ncode != expected:
            errors.append("%d code slots, expected %d" % (ncode, expected))
        for i in range(ncode):
            h = cd[hash_off + i * hash_size:hash_off + (i + 1) * hash_size]
            page_data = data[i * size:min((i + 1) * size, limit)]
            if h != digest(hash_type, page_data):
                errors.append("page %d of CodeDirectory %#x" % (i, slot))
        for n in range(1, nspecial + 1):
            h = cd[hash_off - n * hash_size:hash_off - (n - 1) * hash_size]
            if n in blobs:
                want = digest(hash_type, blobs[n])
            elif n == 1 and info is not None:
                want = digest(hash_type, info)
            elif n == 3 and resources is not None:
                want = digest(hash_type, resources)
            elif n == 6 and rep is not None:
                want = digest(hash_type, rep)
            else:
                want = bytes(hash_size)
            if h != want:
                errors.append("special slot %d of CodeDirectory %#x" %
                              (n, slot))
        directories.append(d)
    out["directories"] = directories
    if 5 in blobs:
        xml = blobs[5][8:]
        out["entitlements"] = xml.decode()
        if 7 not in blobs:
            errors.append("no DER entitlements")
        elif blobs[7][8:] != der_entitlements(xml):
            errors.append("the DER entitlements are not those of the XML")
    if 0x10000 in blobs:
        out["cms_size"] = len(blobs[0x10000]) - 8
        if args.cms_out and not args.written:
            open(args.cms_out, "wb").write(blobs[0x10000][8:])
            open(args.cd_out, "wb").write(blobs[0])
            args.written = True
    if 2 in blobs:
        out["requirements"] = blobs[2].hex()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("file")
    parser.add_argument("--info")
    parser.add_argument("--resources")
    parser.add_argument("--cms-out")
    parser.add_argument("--cd-out")
    args = parser.parse_args()
    args.written = False
    data = open(args.file, "rb").read()
    results = []
    magic = struct.unpack_from(">I", data)[0]
    if data[-512:-508] == b"koly":
        results.append(check_image(data, args))
    elif magic in (0xCAFEBABE, 0xCAFEBABF):
        count = struct.unpack_from(">I", data, 4)[0]
        for i in range(count):
            if magic == 0xCAFEBABE:
                _, _, off, size, _ = struct.unpack_from(">IIIII", data,
                                                        8 + 20 * i)
            else:
                _, _, off, size, _, _ = struct.unpack_from(">IIQQII", data,
                                                           8 + 32 * i)
            results.append(check_slice(data[off:off + size], args))
    else:
        results.append(check_slice(data, args))
    for i, r in enumerate(results):
        for key in sorted(r):
            if key == "errors":
                for error in r[key]:
                    print("%d.error=%s" % (i, error))
            elif key == "directories":
                for n, d in enumerate(r[key]):
                    for k in sorted(d):
                        print("%d.cd%d.%s=%s" % (i, n, k, text(d[k])))
            else:
                print("%d.%s=%s" % (i, key, text(r[key])))
    return 1 if any(r["errors"] for r in results) else 0


def text(value):
    if isinstance(value, list):
        return ",".join(str(v) for v in value)
    return str(value).replace("\n", "\\n")


if __name__ == "__main__":
    sys.exit(main())
