/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

// ZipReader. Python's zipfile writes the good archives, and Python changes
// bytes of them for the damaged ones.

#include "common/formats/archive/zip-reader.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Writes all archives of the tests into the current directory.
const char Script[] = R"(
import io, struct, time, zipfile

def info(name, mode, method=zipfile.ZIP_STORED, host=3):
    i = zipfile.ZipInfo(name, (2001, 2, 3, 4, 5, 6))
    i.create_system = host
    i.external_attr = mode << 16
    i.compress_type = method
    return i

def good(path, zip64=False):
    out = io.BytesIO()
    with zipfile.ZipFile(out, 'w') as z:
        z.writestr(info('dir/', 0o40750), '')
        z.writestr(info('dir/stored', 0o100640), 'stored data')
        z.writestr(info('dir/deflated', 0o104755, zipfile.ZIP_DEFLATED),
                   'x' * 100000)
        z.writestr(info('link', 0o120777), 'dir/stored')
        z.writestr(info('fifo', 0o10644), '')
        z.writestr(info('dos', 0, host=0), 'dos')
        z.writestr(info('twice', 0o100644), 'one')
        z.writestr(info('twice', 0o100644), 'two')
        if zip64:
            with z.open(info('big', 0o100644), 'w', force_zip64=True) as f:
                f.write(b'zip64')
    open(path, 'wb').write(out.getvalue())
    return out.getvalue()

data = good('good.zip')
open('dostime', 'w').write(
    str(int(time.mktime((2001, 2, 3, 4, 5, 6, 0, 0, -1)))))
good('zip64.zip', zip64=True)

# A data descriptor: zipfile uses one for a stream that cannot seek.
class Stream(io.RawIOBase):
    def __init__(self):
        self.data = b''
    def writable(self):
        return True
    def write(self, b):
        self.data += bytes(b)
        return len(b)

for name, force in (('descriptor.zip', False), ('descriptor64.zip', True)):
    s = Stream()
    with zipfile.ZipFile(s, 'w') as z:
        with z.open(info('a', 0o100644, zipfile.ZIP_DEFLATED), 'w',
                    force_zip64=force) as f:
            f.write(b'abc' * 1000)
        with z.open(info('b', 0o100644), 'w', force_zip64=force) as f:
            f.write(b'b')
    open(name, 'wb').write(s.data)

# The extended timestamp and the old UNIX field.
out = io.BytesIO()
with zipfile.ZipFile(out, 'w') as z:
    i = info('ut', 0o100644)
    i.extra = struct.pack('<HHBi', 0x5455, 5, 1, 1000000000)
    z.writestr(i, '')
    i = info('ux', 0o100644)
    i.extra = struct.pack('<HHii', 0x5855, 8, 7, -5)
    z.writestr(i, '')
open('times.zip', 'wb').write(out.getvalue())

with zipfile.ZipFile('bzip2.zip', 'w') as z:
    z.writestr(info('b', 0o100644, zipfile.ZIP_BZIP2), 'data')

with zipfile.ZipFile('empty.zip', 'w') as z:
    pass

central = data.index(b'PK\x01\x02')
end = data.rindex(b'PK\x05\x06')

def put(path, changes, extra=b'', base=data):
    b = bytearray(base)
    for at, value in changes:
        b[at:at + len(value)] = value
    open(path, 'wb').write(bytes(b) + extra)

second = data.index(b'PK\x03\x04', 4)
stored = data.index(b'stored data')
put('front.zip', [], base=b'junk' + data)
put('crc.zip', [(stored, b'S')])
put('trailing.zip', [], extra=b'x')
put('cut1.zip', [], base=data[:-1])
put('cut22.zip', [], base=data[:-22])
put('half.zip', [], base=data[:len(data) // 2])
put('name.zip', [(30, b'D')])
put('method.zip', [(8, struct.pack('<H', 8))])
put('encrypted.zip', [(6, struct.pack('<H', 1)),
                      (central + 8, struct.pack('<H', 1))])
put('disk.zip', [(end + 4, struct.pack('<H', 1))])
put('count.zip', [(end + 8, struct.pack('<HH', 2, 2))])
put('overlap.zip', [(central + 46 + len('dir/') + 42, struct.pack('<I', 0))])
put('cdoffset.zip', [(end + 16, struct.pack('<I', central + 1))])
# The local header of the second entry is not the one of the directory.
put('hidden.zip', [(second + 30, b'DIR')])
# Two end records that both fit: a comment that holds a second one.
comment = struct.pack('<IHHHHIIH', 0x06054b50, 0, 0, 0, 0, 0, 0, 0)
put('two.zip', [(end + 20, struct.pack('<H', len(comment)))], extra=comment)
open('garbage.zip', 'wb').write(b'PK\x05\x06' * 100)
)";

void build() {
  harness::requirePython();
  harness::runPython(Script);
}

struct Opened {
  std::string bytes;
  archive::ZipReader reader;
  std::string error;
  bool ok;
  std::unique_ptr<archive::MemorySource> source;
};

void open(const std::string &name, Opened &zip,
          const archive::ZipLimits &limits = archive::ZipLimits()) {
  REQUIRE(ut::readFile(ut::tmpDir() + "/" + name, zip.bytes));
  zip.source.reset(new archive::MemorySource(
      reinterpret_cast<const uint8_t *>(zip.bytes.data()), zip.bytes.size()));
  zip.ok = zip.reader.open(*zip.source, limits, zip.error);
}

bool readEntry(const Opened &zip, const archive::ZipEntry &entry,
               std::string &data, std::string &error) {
  compress::MemorySink sink;
  const bool ok = zip.reader.read(entry, sink, error);
  data.assign(sink.bytes.begin(), sink.bytes.end());
  return ok;
}

const archive::ZipEntry &find(const Opened &zip, const std::string &name) {
  for (const archive::ZipEntry &entry : zip.reader.entries()) {
    if (entry.name == name)
      return entry;
  }

  REQUIRE(false);
  return zip.reader.entries().front();
}

} // unnamed namespace

TEST("ZipReader lists and reads the entries that Python wrote") {
  build();

  for (const char *name : {"good.zip", "zip64.zip"}) {
    ut::Context context(name);
    Opened zip;
    open(name, zip);
    REQUIRE(zip.ok);
    CHECK(zip.reader.gaps().empty());
    CHECK_EQ(zip.reader.entries().size(),
             std::string(name) == "good.zip" ? size_t(8) : size_t(9));
    CHECK_EQ(find(zip, "dir/").type, archive::ZIP_DIRECTORY);
    CHECK_EQ(find(zip, "dir/").mode, 0750u);
    CHECK_EQ(find(zip, "dir/deflated").mode, 04755u);
    CHECK_EQ(find(zip, "link").type, archive::ZIP_SYMLINK);
    CHECK_EQ(find(zip, "fifo").type, archive::ZIP_OTHER);
    CHECK(!find(zip, "dos").hasMode);
    CHECK(find(zip, "dir/deflated").hasType);
    // A DOS time is local time.
    std::string expected;
    REQUIRE(ut::readFile(ut::tmpDir() + "/dostime", expected));
    CHECK_EQ(std::to_string(find(zip, "dos").mtime), expected);
    std::string data, error;
    REQUIRE(readEntry(zip, find(zip, "dir/stored"), data, error));
    CHECK_EQ(data, "stored data");
    REQUIRE(readEntry(zip, find(zip, "dir/deflated"), data, error));
    CHECK_EQ(data, std::string(100000, 'x'));
    REQUIRE(readEntry(zip, find(zip, "link"), data, error));
    CHECK_EQ(data, "dir/stored");
    size_t twice = 0;

    for (const archive::ZipEntry &entry : zip.reader.entries())
      twice += entry.name == "twice";

    CHECK_EQ(twice, 2u);
  }

  Opened zip64;
  open("zip64.zip", zip64);
  std::string data, error;
  REQUIRE(readEntry(zip64, find(zip64, "big"), data, error));
  CHECK_EQ(data, "zip64");
}

TEST("ZipReader reads data descriptors, times, empty and unsupported") {
  build();

  for (const char *name : {"descriptor.zip", "descriptor64.zip"}) {
    ut::Context context(name);
    Opened zip;
    open(name, zip);
    REQUIRE(zip.ok);
    CHECK(zip.reader.gaps().empty());
    std::string data, error;
    REQUIRE(readEntry(zip, find(zip, "a"), data, error));
    CHECK_EQ(data.size(), 3000u);
    REQUIRE(readEntry(zip, find(zip, "b"), data, error));
    CHECK_EQ(data, "b");
  }

  Opened times;
  open("times.zip", times);
  REQUIRE(times.ok);
  CHECK_EQ(find(times, "ut").mtime, 1000000000);
  CHECK_EQ(find(times, "ux").mtime, -5);

  Opened empty;
  open("empty.zip", empty);
  REQUIRE(empty.ok);
  CHECK(empty.reader.entries().empty());

  Opened bzip2;
  open("bzip2.zip", bzip2);
  REQUIRE(bzip2.ok);
  std::string data, error;
  CHECK(!readEntry(bzip2, find(bzip2, "b"), data, error));
  CHECK_CONTAINS(error, "unknown compression method 12");

  Opened encrypted;
  open("encrypted.zip", encrypted);
  REQUIRE(encrypted.ok);
  CHECK_EQ(find(encrypted, "dir/").unsupported, "encrypted");
}

TEST("ZipReader refuses a damaged structure") {
  build();
  const std::map<std::string, std::string> expected = {
      {"cut1.zip", "no end record"},
      {"cut22.zip", "no end record"},
      {"half.zip", "no end record"},
      {"trailing.zip", "no end record"},
      {"garbage.zip", "no end record"},
      {"two.zip", "two end records"},
      {"front.zip", "in front of the archive"},
      {"name.zip", "local header differs"},
      {"hidden.zip", "local header differs"},
      {"method.zip", "local header differs"},
      {"disk.zip", "several disks"},
      {"count.zip", "number of entries"},
      {"overlap.zip", "overlapping"},
      {"cdoffset.zip", "central directory is not where"}};

  for (const auto &test : expected) {
    ut::Context context(test.first);
    Opened zip;
    open(test.first, zip);
    CHECK(!zip.ok);
    CHECK_CONTAINS(zip.error, test.second);
    CHECK(zip.reader.entries().empty());
  }
}

TEST("ZipReader checks the CRC and the limits") {
  build();
  Opened zip;
  open("crc.zip", zip);
  REQUIRE(zip.ok);
  std::string data, error;
  CHECK(!readEntry(zip, find(zip, "dir/stored"), data, error));
  CHECK_CONTAINS(error, "wrong CRC");

  Opened limited;
  archive::ZipLimits limits;
  limits.maxEntries = 3;
  open("good.zip", limited, limits);
  CHECK(!limited.ok);
  CHECK_CONTAINS(limited.error, "more than 3 entries");
  limits = archive::ZipLimits();
  limits.maxDirectoryBytes = 10;
  open("good.zip", limited, limits);
  CHECK(!limited.ok);
}
