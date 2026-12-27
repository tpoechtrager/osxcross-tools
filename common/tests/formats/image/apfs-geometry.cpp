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

// The sizes that newfs_apfs of macOS 27 chose for raw images of these numbers
// of blocks, on both sides of most steps.

#include "common/formats/image/apfs/geometry.h"

#include "test-framework/test.h"

using namespace image::apfs;

namespace {

struct Measured {
  uint64_t blocks;
  uint32_t descriptorBlocks;
  uint32_t dataBlocks;
  uint32_t maxVolumes;
  uint64_t ipBlocks;
  uint32_t ipBitmapBlocks;
  uint32_t ipQueueNodeLimit;
  uint32_t mainQueueNodeLimit;
  uint64_t ipStart;
};

const Measured Measurements[] = {
    {128, 8, 52, 1, 6, 1, 1, 1, 77},
    {2560, 8, 52, 1, 6, 1, 1, 1, 77},
    {4096, 8, 52, 1, 6, 1, 1, 1, 77},
    {4544, 8, 52, 1, 6, 1, 1, 1, 77},
    {4545, 8, 124, 1, 6, 1, 1, 3, 149},
    {9088, 8, 124, 1, 6, 1, 1, 3, 149},
    {9089, 8, 124, 1, 6, 1, 1, 3, 149},
    {13632, 8, 124, 1, 6, 1, 1, 3, 149},
    {13633, 8, 160, 1, 6, 1, 1, 4, 185},
    {22720, 8, 196, 1, 6, 1, 1, 5, 221},
    {22721, 8, 232, 1, 6, 1, 1, 6, 257},
    {84581, 8, 348, 1, 12, 1, 1, 19, 373},
    {127232, 8, 384, 1, 15, 1, 1, 28, 409},
    {127233, 8, 388, 1, 15, 1, 1, 29, 413},
    {131072, 8, 388, 1, 15, 1, 1, 29, 413},
    {131073, 12, 644, 2, 18, 1, 1, 29, 673},
    {181760, 12, 688, 2, 21, 1, 1, 40, 717},
    {181761, 12, 692, 2, 21, 1, 1, 41, 721},
    {262143, 12, 760, 2, 27, 1, 1, 58, 789},
    {262144, 16, 992, 2, 27, 1, 1, 116, 1025},
    {262145, 20, 1248, 3, 30, 1, 1, 116, 1285},
    {263552, 20, 1248, 3, 30, 1, 1, 116, 1285},
    {263553, 20, 1252, 3, 30, 1, 1, 117, 1289},
    {265824, 20, 1252, 3, 30, 1, 1, 117, 1289},
    {265825, 20, 1256, 3, 30, 1, 1, 118, 1293},
    {393216, 20, 1480, 3, 39, 1, 1, 174, 1517},
    {393217, 24, 1736, 4, 42, 1, 1, 174, 1777},
    {454400, 24, 1840, 4, 45, 1, 1, 200, 1881},
    {454401, 24, 1844, 4, 45, 1, 1, 201, 1885},
    {524288, 24, 1964, 4, 51, 1, 1, 231, 2005},
    {524289, 28, 2220, 5, 54, 1, 1, 231, 2265},
    {640704, 28, 2424, 5, 63, 1, 1, 282, 2469},
    {640705, 32, 2428, 5, 63, 1, 1, 283, 2477},
    {724768, 32, 2828, 6, 72, 1, 1, 319, 2877},
    {724769, 36, 2832, 6, 72, 1, 1, 320, 2885},
    {756576, 36, 2884, 6, 75, 1, 1, 333, 2937},
    {756577, 36, 2888, 6, 75, 1, 1, 334, 2941},
    {808832, 36, 3232, 7, 78, 1, 1, 356, 3285},
    {808833, 40, 3236, 7, 78, 1, 1, 357, 3293},
    {917504, 40, 3424, 7, 87, 1, 1, 404, 3481},
    {917505, 44, 3680, 8, 90, 1, 1, 404, 3741},
    {1045120, 44, 3904, 8, 99, 1, 1, 460, 3965},
    {1045121, 44, 3908, 8, 99, 1, 1, 461, 3969},
    {1047392, 44, 3908, 8, 99, 1, 1, 461, 3969},
    {1047393, 44, 3912, 8, 99, 1, 1, 462, 3973},
    {1048575, 44, 3912, 8, 99, 1, 1, 462, 3973},
    {1048576, 48, 4112, 8, 99, 1, 1, 512, 4177},
    {1179648, 48, 4368, 9, 111, 1, 1, 512, 4433},
    {1179649, 52, 4624, 10, 114, 1, 1, 512, 4693},
    {1310720, 52, 4624, 10, 123, 1, 1, 512, 4693},
    {1310721, 56, 4880, 11, 126, 1, 1, 512, 4953},
    {1572864, 56, 5136, 12, 147, 1, 1, 512, 5209},
    {1572865, 60, 5392, 13, 150, 1, 1, 512, 5469},
    {2621440, 76, 7184, 20, 243, 1, 1, 512, 7277},
    {2621441, 80, 7440, 21, 246, 1, 1, 512, 7537},
    {4718592, 116, 11280, 36, 438, 1, 1, 512, 11413},
    {4718593, 120, 11536, 37, 441, 1, 1, 512, 11673},
    {6684672, 156, 15120, 51, 618, 1, 1, 512, 15293},
    {6684673, 160, 15376, 52, 621, 1, 1, 512, 15553},
    {8781824, 196, 19216, 67, 813, 1, 1, 512, 19429},
    {8781825, 200, 19472, 68, 816, 1, 1, 512, 19689},
    {10878976, 236, 23312, 83, 1005, 1, 1, 512, 23565},
    {10878977, 240, 23568, 84, 1008, 1, 1, 512, 23825},
    {12058624, 260, 25616, 92, 1113, 1, 1, 512, 25893},
    {12058625, 264, 25872, 93, 1116, 1, 1, 512, 26153},
    {12288000, 264, 26128, 94, 1134, 1, 1, 512, 26409},
    {12288001, 264, 26136, 94, 1137, 1, 3, 512, 26417},
    {12320768, 264, 26136, 94, 1137, 1, 3, 512, 26417},
    {12320769, 268, 26392, 95, 1140, 1, 3, 512, 26677},
    {12582912, 268, 26648, 96, 1164, 1, 3, 512, 26933},
    {12582913, 272, 26904, 97, 1167, 1, 3, 512, 27193},
    {12713984, 272, 26904, 97, 1176, 1, 3, 512, 27193},
    {12713985, 276, 27160, 98, 1179, 1, 3, 512, 27453},
    {12976128, 276, 27416, 99, 1200, 1, 3, 512, 27709},
    {12976129, 280, 27672, 100, 1203, 1, 3, 512, 27969},
    {36929536, 280, 27672, 100, 3408, 1, 3, 512, 27969},
    {36929537, 280, 27676, 100, 3411, 1, 4, 512, 27973},
    {49217536, 280, 27676, 100, 4542, 1, 4, 512, 27973},
    {49217537, 280, 27680, 100, 4545, 1, 5, 512, 27977},
    {61538304, 280, 27680, 100, 5679, 1, 5, 512, 27977},
    {61538305, 280, 27684, 100, 5682, 1, 6, 512, 27981},
    {355074048, 280, 27776, 100, 32766, 1, 29, 512, 28073},
    {355074049, 280, 27776, 100, 32772, 2, 29, 512, 28089},
    {528482304, 280, 27832, 100, 48768, 2, 43, 512, 28145},
    {528482305, 280, 27832, 100, 48774, 2, 43, 512, 28145},
    {529301504, 280, 27832, 100, 48846, 2, 43, 512, 28145},
    {529301505, 280, 27836, 100, 48849, 2, 44, 512, 28149},
    {536870912, 280, 27836, 100, 49545, 2, 44, 512, 28149},
};

Geometry compute(uint64_t blocks) {
  Geometry geometry;
  std::string error;
  REQUIRE(computeGeometry(blocks, geometry, error));
  return geometry;
}

std::string refusal(uint64_t blocks) {
  Geometry geometry;
  std::string error;
  CHECK(!computeGeometry(blocks, geometry, error));
  return error;
}

} // unnamed namespace

TEST("APFS geometry as newfs_apfs chooses it") {
  for (const Measured &expected : Measurements) {
    ut::Context context(std::to_string(expected.blocks) + " blocks");
    const Geometry geometry = compute(expected.blocks);
    CHECK_EQ(geometry.blocks, expected.blocks);
    CHECK_EQ(geometry.descriptorBlocks, expected.descriptorBlocks);
    CHECK_EQ(geometry.dataBlocks, expected.dataBlocks);
    CHECK_EQ(geometry.maxVolumes, expected.maxVolumes);
    CHECK_EQ(geometry.ipBlocks, expected.ipBlocks);
    CHECK_EQ(geometry.ipBitmapBlocks, expected.ipBitmapBlocks);
    CHECK_EQ(geometry.ipBitmapRingBlocks, 16 * expected.ipBitmapBlocks);
    CHECK_EQ(geometry.ipQueueNodeLimit, expected.ipQueueNodeLimit);
    CHECK_EQ(geometry.mainQueueNodeLimit, expected.mainQueueNodeLimit);
    CHECK_EQ(geometry.ipStart, expected.ipStart);
  }
}

TEST("APFS geometry: places, chunks and nx_ephemeral_info") {
  // 32 MiB and 2016 GiB, from newfs_apfs.
  Geometry geometry = compute(8192);
  CHECK_EQ(geometry.chunks, 1u);
  CHECK_EQ(geometry.cibs, 1u);
  CHECK_EQ(geometry.cabs, 0u);
  CHECK_EQ(geometry.ephemeralInfo, 0x300040001ull);
  CHECK_EQ(geometry.descriptorStart, 1u);
  CHECK_EQ(geometry.dataStart, 9u);
  CHECK_EQ(geometry.ipBitmapStart, 133u);
  CHECK_EQ(geometry.ipStart, 149u);
  CHECK_EQ(geometry.metadataStart, 155u);

  geometry = compute(528482304);
  CHECK_EQ(geometry.chunks, 16128u);
  CHECK_EQ(geometry.cibs, 128u);
  CHECK_EQ(geometry.ephemeralInfo, 0x800040001ull);
  CHECK_EQ(geometry.ipBitmapStart, 28113u);
  CHECK_EQ(geometry.metadataStart, 28145u + 48768u);

  CHECK_EQ(compute(528482305).cibs, 129u);
  CHECK_EQ(compute(2560).ephemeralInfo, 0x100040001ull);
}

TEST("APFS geometry: limits") {
  CHECK_EQ(compute(MaxContainerBlocks).cibs, 131u);
  CHECK_CONTAINS(refusal(MaxContainerBlocks + 1), "above 2 TiB");
  CHECK_CONTAINS(refusal(~0ull), "above 2 TiB");

  // One block behind the areas.
  CHECK_EQ(compute(84).metadataStart, 83u);
  CHECK_CONTAINS(refusal(83), "83 blocks is too small");
  CHECK_CONTAINS(refusal(0), "too small");
}
