/* libm against macOS 26: results of the functions of math.h for fixed inputs, produced by Apple's libm on x86_64
   (the table E holds the bits of the results in the order of the calls). musl's libm differs from Apple's x86_64 libm by up to 1 ULP in most elementary functions (2 for tan and erf, 3 for
   erfc and lgamma, 5 for tgamma, 8 for lgammaf, measured with 148 inputs each); the check allows 4 ULP (tgamma 8,
   lgamma 16) and nothing for the exact functions. The sign of a zero result and NaN must match. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The inputs must be the same bits on every target: no fused multiply-add in rnd(). */
#pragma STDC FP_CONTRACT OFF

static uint64_t s = 88172645463325252ull;
static double rnd(double lo, double hi) {
  s ^= s << 13;
  s ^= s >> 7;
  s ^= s << 17;
  return lo + (hi - lo) * ((s >> 11) * (1.0 / 9007199254740992.0));
}
static const double sp[] = {0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 2.0, 3.0, 1e-300, 1e300, 1e-10, 710.0, -745.0, 0.1, 100.0,
                            1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0, 4.9e-324, 1.7976931348623157e308, 0.9999999999999999,
                            1.0000000000000002, 123456.789, 5e-5, 6.5, -2.5, 2.5, 0.49999999999999994};
#define NSP (int)(sizeof sp / sizeof sp[0])
#define N 6
#define NAN_BITS 0xffffffffffffffffull
static const uint64_t E[] = {
    0x3ff921fb54442d18ull, 0x3ff921fb54442d18ull, 0x0ull, 0x400921fb54442d18ull,
    0x3ff0c152382d7365ull, 0x4000c152382d7366ull, NAN_BITS, NAN_BITS,
    0x3ff921fb54442d18ull, NAN_BITS, 0x3ff921fb543d4de0ull, NAN_BITS,
    NAN_BITS, 0x3ff787b22ce3f590ull, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x3ff921fb54442d18ull, NAN_BITS,
    0x3e50000000000000ull, NAN_BITS, NAN_BITS, 0x3ff921c6e67e5682ull,
    NAN_BITS, NAN_BITS, NAN_BITS, 0x3ff0c152382d7366ull,
    0x3ff9f4f205631112ull, 0x4002717ddcbd8a6eull, 0x4001f9043cc8680dull, 0x3fe58ec64c910c9aull,
    0x3ffae746ebcc5067ull, 0x3fd815ffa851bfb9ull, 0x3fc90fdbull, 0x3fc90fdbull,
    0x0ull, 0x40490fdaull, 0x3f860a91ull, 0x40060a92ull,
    NAN_BITS, NAN_BITS, 0x3fc90fdbull, NAN_BITS,
    0x3fc90fdbull, NAN_BITS, NAN_BITS, 0x3fbc3d91ull,
    NAN_BITS, NAN_BITS, NAN_BITS, NAN_BITS,
    0x3fc90fdbull, NAN_BITS, 0x0ull, 0x0ull,
    NAN_BITS, 0x3fc90e37ull, NAN_BITS, NAN_BITS,
    NAN_BITS, 0x3f860a91ull, 0x3fe7a085ull, 0x3f1e65ffull,
    0x3f211936ull, 0x3f74a541ull, 0x3e23bf3dull, 0x3fda2b99ull,
    0x0ull, 0x8000000000000000ull, 0x3ff921fb54442d18ull, 0xbff921fb54442d18ull,
    0x3fe0c152382d7365ull, 0xbfe0c152382d7365ull, NAN_BITS, NAN_BITS,
    0x1a56e1fc2f8f359ull, NAN_BITS, 0x3ddb7cdfd9d7bdbbull, NAN_BITS,
    NAN_BITS, 0x3fb9a49276037884ull, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x1ull, NAN_BITS,
    0x3ff921fb50442d18ull, NAN_BITS, NAN_BITS, 0x3f0a36e2eb4b2cc6ull,
    NAN_BITS, NAN_BITS, NAN_BITS, 0x3fe0c152382d7365ull,
    0x3fd20d273ad82defull, 0x3fd01ac82bbca293ull, 0x3fdb17b85cecf21aull, 0x3fc570f5ea3797f6ull,
    0xbff6ff1c606c10ceull, 0x3fb7d9bc64928932ull, 0x0ull, 0x80000000ull,
    0x3fc90fdaull, 0xbfc90fdaull, 0x3f060a92ull, 0xbf060a92ull,
    NAN_BITS, NAN_BITS, 0x0ull, NAN_BITS,
    0x2edbe6ffull, NAN_BITS, NAN_BITS, 0x3dcd2494ull,
    NAN_BITS, NAN_BITS, NAN_BITS, NAN_BITS,
    0x0ull, NAN_BITS, 0x3fc90fdaull, 0x3fc90fdaull,
    NAN_BITS, 0x3851b717ull, NAN_BITS, NAN_BITS,
    NAN_BITS, 0x3f060a92ull, 0xbf30de56ull, 0x3fa05143ull,
    0x3e21e140ull, 0x3f01b8c8ull, 0x3f637d27ull, 0xbd14d104ull,
    0x0ull, 0x8000000000000000ull, 0x3fe921fb54442d18ull, 0xbfe921fb54442d18ull,
    0x3fddac670561bb50ull, 0xbfddac670561bb50ull, 0x3ff1b6e192ebbe45ull, 0x3ff3fc176b7a8560ull,
    0x1a56e1fc2f8f359ull, 0x3ff921fb54442d18ull, 0x3ddb7cdfd9d7bdbbull, 0x3ff91c367668c617ull,
    0xbff91c7bd86f33fcull, 0x3fb983e282e2cc4dull, 0x3ff8f905eb2def22ull, 0x3ff921fb54442d18ull,
    0xbff921fb54442d18ull, NAN_BITS, 0x1ull, 0x3ff921fb54442d18ull,
    0x3fe921fb54442d18ull, 0x3fe921fb54442d19ull, 0x3ff921f2d5f068d7ull, 0x3f0a36e2eabe6ffaull,
    0x3ff6b0bae830c070ull, 0xbff30b6d796a4da8ull, 0x3ff30b6d796a4da8ull, 0x3fddac670561bb4full,
    0x3ff59206ce61d8a7ull, 0x3ff76612d43f494dull, 0x3ff8cca088024419ull, 0xbff8c2c27ce55963ull,
    0xbff766c284ab259aull, 0xbff6c389f343829cull, 0x0ull, 0x80000000ull,
    0x3f490fdbull, 0xbf490fdbull, 0x3eed6338ull, 0xbeed6338ull,
    0x3f8db70dull, 0x3f9fe0bbull, 0x0ull, 0x3fc90fdaull,
    0x2edbe6ffull, 0x3fc8e1b4ull, 0xbfc8e3dfull, 0x3dcc1f14ull,
    0x3fc7c82full, 0x3fc90fdaull, 0xbfc90fdaull, NAN_BITS,
    0x0ull, 0x3fc90fdaull, 0x3f490fdbull, 0x3f490fdbull,
    0x3fc90f97ull, 0x3851b717ull, 0x3fb585d7ull, 0xbf985b6cull,
    0x3f985b6cull, 0x3eed6338ull, 0xbfb61489ull, 0xbfc02feaull,
    0x3fc21edcull, 0xbfa628b3ull, 0xbf37fe56ull, 0xbfc6391eull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x3fe14a280fb5068cull, 0x3fe14a280fb5068cull,
    0x3fec1528065b7d50ull, 0x3fec1528065b7d50ull, 0xbfdaa22657537205ull, 0xbfefae04be85e5d2ull,
    0x3ff0000000000000ull, 0xbfe2699022adc4c0ull, 0x3ff0000000000000ull, 0x3fefffffff063930ull,
    0xbfecead5c656161aull, 0x3fefd712f9a817c1ull, 0x3feb981dbf665fdfull, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x3ff0000000000000ull, 0xbfefffe62ecfab75ull,
    0x3fe14a280fb5068dull, 0x3fe14a280fb5068aull, 0x3faa74d27c41b22aull, 0x3fefffffff543389ull,
    0x3fef4034b145c3c8ull, 0xbfe9a2f7ef858b7dull, 0xbfe9a2f7ef858b7dull, 0x3fec1528065b7d50ull,
    0x3fd53247f9ecec29ull, 0x3fb7508dc2b23b52ull, 0xbfe320811228aab9ull, 0x3fed31305f43cfc2ull,
    0x3fb743a5be3664bcull, 0xbfefb024cf02568aull, 0x3f800000ull, 0x3f800000ull,
    0x3f0a5140ull, 0x3f0a5140ull, 0x3f60a940ull, 0x3f60a940ull,
    0xbed51133ull, 0xbf7d7026ull, 0x3f800000ull, NAN_BITS,
    0x3f800000ull, 0x3f800000ull, 0xbf6756aeull, 0x3f7eb898ull,
    0x3f5cc0eeull, NAN_BITS, NAN_BITS, NAN_BITS,
    0x3f800000ull, NAN_BITS, 0x3f0a5140ull, 0x3f0a5140ull,
    0x3d53e807ull, 0x3f800000ull, 0x3f7a01a6ull, 0xbf4d17bfull,
    0xbf4d17bfull, 0x3f60a940ull, 0x3f6bd2e4ull, 0x3e3fc291ull,
    0xbf7fa3ecull, 0x3e8013d0ull, 0xbd2b8aa8ull, 0x3b610c9full,
    0x0ull, 0x8000000000000000ull, 0x3feaed548f090ceeull, 0xbfeaed548f090ceeull,
    0x3fdeaee8744b05f0ull, 0xbfdeaee8744b05f0ull, 0x3fed18f6ead1b446ull, 0x3fc210386db6d55bull,
    0x1a56e1fc2f8f359ull, 0xbfea2c16b010e386ull, 0x3ddb7cdfd9d7bdbbull, 0x3f0f9bd0303f6fafull,
    0x3fdb683ccbc86662ull, 0x3fb98eaecb8bcb2cull, 0xbfe03425b78c4db8ull, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x1ull, 0x3f7452fc98b34e96ull,
    0x3feaed548f090cedull, 0x3feaed548f090cefull, 0xbfeff50e60ab53f9ull, 0x3f0a36e2eaed5994ull,
    0x3fcb890d40c6cb3cull, 0xbfe326af0dcfcab0ull, 0x3fe326af0dcfcab0ull, 0x3fdeaee8744b05efull,
    0xbfd37200df7d2458ull, 0xbfec7bf2b7f8d026ull, 0x3fefc9911a0ce937ull, 0xbfe4d5dc22c55ea0ull,
    0x3fef857937f10f37ull, 0x3fee640edaea205eull, 0x0ull, 0x80000000ull,
    0x3f576aa4ull, 0xbf576aa4ull, 0x3ef57744ull, 0xbef57744ull,
    0x3f68c7b7ull, 0x3e1081c3ull, 0x0ull, NAN_BITS,
    0x2edbe6ffull, 0x387cde82ull, 0x3edb41e6ull, 0x3dcc7577ull,
    0xbf01a12eull, NAN_BITS, NAN_BITS, NAN_BITS,
    0x0ull, NAN_BITS, 0x3f576aa4ull, 0x3f576aa4ull,
    0xbf7fa83dull, 0x3851b717ull, 0x3e5c486aull, 0xbf193578ull,
    0x3f193578ull, 0x3ef57744ull, 0xbf2fd620ull, 0xbf3fc88bull,
    0x3eeee3b7ull, 0x3f00446bull, 0xbf728843ull, 0x3f24dd76ull,
    0x0ull, 0x8000000000000000ull, 0x3ff8eb245cbee3a5ull, 0xbff8eb245cbee3a5ull,
    0x3fe17b4f5bf3474aull, 0xbfe17b4f5bf3474aull, 0xc0017af62e0950f8ull, 0xbfc23ef71254b86full,
    0x1a56e1fc2f8f359ull, 0x3ff6be411f37ac78ull, 0x3ddb7cdfd9d7bdbbull, 0x3f0f9bd03136287dull,
    0xbfde54309fd3fbcdull, 0x3fb9af8877430b7full, 0xbfe2ca74d62b5d38ull, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x1ull, 0xbf74530cfe729483ull,
    0x3ff8eb245cbee3a3ull, 0x3ff8eb245cbee3a9ull, 0xc03353a85fe8d6d5ull, 0x3f0a36e2eb7a1660ull,
    0x3fcc320b15c520e8ull, 0x3fe7e79b4e00bb14ull, 0xbfe7e79b4e00bb14ull, 0x3fe17b4f5bf3474aull,
    0x3ff2c2f6c63015abull, 0xc0254e307af5b78bull, 0x40047a3b765405acull, 0xbffa13968d2f86b7ull,
    0x3fe306f8657f3059ull, 0x3fe1c8e4ed27f485ull, 0x0ull, 0x80000000ull,
    0x3fc75923ull, 0xbfc75923ull, 0x3f0bda7bull, 0xbf0bda7bull,
    0xc00bd7b1ull, 0xbe11f7b9ull, 0x0ull, NAN_BITS,
    0x2edbe6ffull, 0x387cde82ull, 0xbef2a185ull, 0x3dcd7c44ull,
    0xbf1653a7ull, NAN_BITS, NAN_BITS, NAN_BITS,
    0x0ull, NAN_BITS, 0x3fc75923ull, 0x3fc75923ull,
    0xc19a6d61ull, 0x3851b717ull, 0x3e619059ull, 0x3f3f3cdaull,
    0xbf3f3cdaull, 0x3f0bda7bull, 0x3fe0caaaull, 0x4078aa41ull,
    0xbeab4f2full, 0xbf0f469eull, 0x3f99c207ull, 0xbf2e1301ull,
    NAN_BITS, NAN_BITS, 0x0ull, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x3ff5124271980434ull, 0x3ffc34366179d427ull,
    NAN_BITS, 0x40859bbfd8b83e43ull, NAN_BITS, 0x401d089d1096b506ull,
    NAN_BITS, NAN_BITS, 0x401531738dcbc626ull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, NAN_BITS, 0x408633ce8fb9f87dull,
    NAN_BITS, 0x3e56a09e667f3bcdull, 0x4028d565fac827d1ull, NAN_BITS,
    0x400478c9f84bea58ull, NAN_BITS, 0x3ff9119c13a31bb0ull, NAN_BITS,
    0x400172eb8cbfd4daull, 0x4008574cae26669bull, 0x400307cc83d2089cull, 0x401027622617bf0aull,
    0x400bdaf1762506edull, 0x4011e4f8caf2f85dull, NAN_BITS, NAN_BITS,
    0x0ull, NAN_BITS, NAN_BITS, NAN_BITS,
    0x3fa89214ull, 0x3fe1a1b3ull, NAN_BITS, 0x7f800000ull,
    NAN_BITS, 0x40e844e9ull, NAN_BITS, NAN_BITS,
    0x40a98b9cull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    NAN_BITS, 0x7f800000ull, 0x0ull, 0x0ull,
    0x4146ab30ull, NAN_BITS, 0x4023c650ull, NAN_BITS,
    0x3fc88ce1ull, NAN_BITS, 0x403246b7ull, 0x40895bc4ull,
    0x3ffa7e9eull, 0x4055d1ecull, 0x407b37a8ull, 0x407b8256ull,
    0x0ull, 0x8000000000000000ull, 0x3fec34366179d427ull, 0xbfec34366179d427ull,
    0x3fdecc2caec5160aull, 0xbfdecc2caec5160aull, 0x3ff719218313d087ull, 0x3ffd185b507edc0eull,
    0x1a56e1fc2f8f359ull, 0x40859bbfd8b83e43ull, 0x3ddb7cdfd9d7bdbbull, 0x401d089d5326d8dfull,
    0xc01d39e37c30e52dull, 0x3fb98eb9e7e5fc3full, 0x40153180a93d3c2aull, 0x7ff0000000000000ull,
    0xfff0000000000000ull, NAN_BITS, 0x1ull, 0x408633ce8fb9f87dull,
    0x3fec34366179d426ull, 0x3fec34366179d428ull, 0x4028d565fac86ff5ull, 0x3f0a36e2eaed5994ull,
    0x400491074933fb77ull, 0xbffa5b0f0be9dcf6ull, 0x3ffa5b0f0be9dcf6ull, 0x3fdecc2caec51609ull,
    0xc011e79c4aaaab55ull, 0x401262383af4370bull, 0x4007ee7a93cc8495ull, 0xc010bb195d278d5bull,
    0xc00d7dc30ae7b224ull, 0x4011fb0ae1043b8bull, 0x0ull, 0x80000000ull,
    0x3f61a1b3ull, 0xbf61a1b3ull, 0x3ef66165ull, 0xbef66165ull,
    0x3fb8c90cull, 0x3fe8c2dbull, 0x0ull, 0x7f800000ull,
    0x2edbe6ffull, 0x40e844ebull, 0xc0e9cf1cull, 0x3dcc75cfull,
    0x40a98c05ull, 0x7f800000ull, 0xff800000ull, NAN_BITS,
    0x0ull, 0x7f800000ull, 0x3f61a1b3ull, 0x3f61a1b3ull,
    0x4146ab30ull, 0x3851b717ull, 0x4024883aull, 0xbfd2d878ull,
    0x3fd2d878ull, 0x3ef66165ull, 0xc07eec54ull, 0x405a2980ull,
    0x405b1fbcull, 0xc080a1aaull, 0xc0880ad9ull, 0x4089d7e7ull,
    0x0ull, 0x8000000000000000ull, 0x7ff0000000000000ull, 0xfff0000000000000ull,
    0x3fe193ea7aad030bull, 0xbfe193ea7aad030bull, NAN_BITS, NAN_BITS,
    0x1a56e1fc2f8f359ull, NAN_BITS, 0x3ddb7cdfd9d7bdbbull, NAN_BITS,
    NAN_BITS, 0x3fb9af93cd234413ull, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x1ull, NAN_BITS,
    0x4032b708872320e2ull, NAN_BITS, NAN_BITS, 0x3f0a36e2eb7a1660ull,
    NAN_BITS, NAN_BITS, NAN_BITS, 0x3fe193ea7aad030aull,
    0x3fd4de6d151c4a58ull, 0xbff3622f50746c40ull, 0x3fdfca9caa417874ull, 0x3fc401222785850cull,
    0xbfe345a05d84b2dbull, 0xbff657a331afbccbull, 0x0ull, 0x80000000ull,
    0x7f800000ull, 0xff800000ull, 0x3f0c9f54ull, 0xbf0c9f54ull,
    NAN_BITS, NAN_BITS, 0x0ull, NAN_BITS,
    0x2edbe6ffull, NAN_BITS, NAN_BITS, 0x3dcd7c9full,
    NAN_BITS, NAN_BITS, NAN_BITS, NAN_BITS,
    0x0ull, NAN_BITS, 0x7f800000ull, 0x7f800000ull,
    NAN_BITS, 0x3851b717ull, NAN_BITS, NAN_BITS,
    NAN_BITS, 0x3f0c9f54ull, 0xbf5aafafull, 0xbe6055e7ull,
    0x3f3de7ffull, 0x3e45bf4eull, 0x3f0f68c5ull, 0xbee45309ull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x3ff8b07551d9f550ull, 0x3ff8b07551d9f550ull,
    0x3ff20ac1862ae8d0ull, 0x3ff20ac1862ae8d0ull, 0x400e18fa0df2d9bcull, 0x402422a497d6185eull,
    0x3ff0000000000000ull, 0x7ff0000000000000ull, 0x3ff0000000000000ull, 0x7fe3e21a464507f9ull,
    0x7ff0000000000000ull, 0x3ff0147f40224b38ull, 0x48e3494a9b171bf5ull, 0x7ff0000000000000ull,
    0x7ff0000000000000ull, NAN_BITS, 0x3ff0000000000000ull, 0x7ff0000000000000ull,
    0x3ff8b07551d9f550ull, 0x3ff8b07551d9f551ull, 0x7ff0000000000000ull, 0x3ff000000055e63cull,
    0x4074c92524bd9ddcull, 0x40188776e4b30aa3ull, 0x40188776e4b30aa3ull, 0x3ff20ac1862ae8d0ull,
    0x40e56ec606919267ull, 0x41873e7c2ff5a128ull, 0x4034a168ce206cc9ull, 0x40f075219f31eb8bull,
    0x408adce1b5dae5c5ull, 0x408d61708cb2d3e4ull, 0x3f800000ull, 0x3f800000ull,
    0x3fc583abull, 0x3fc583abull, 0x3f90560cull, 0x3f90560cull,
    0x4070c7d0ull, 0x41211525ull, 0x3f800000ull, 0x7f800000ull,
    0x3f800000ull, 0x7f800000ull, 0x7f800000ull, 0x3f80a3faull,
    0x7f800000ull, 0x7f800000ull, 0x7f800000ull, NAN_BITS,
    0x3f800000ull, 0x7f800000ull, 0x3fc583abull, 0x3fc583abull,
    0x7f800000ull, 0x3f800000ull, 0x43a64929ull, 0x40c43bb7ull,
    0x40c43bb7ull, 0x3f90560cull, 0x4afb5b0cull, 0x3f948a6cull,
    0x45e49667ull, 0x4026230eull, 0x40689681ull, 0x4747ba85ull,
    0x0ull, 0x8000000000000000ull, 0x3ff2cd9fc44eb982ull, 0xbff2cd9fc44eb982ull,
    0x3fe0acd00fe63b97ull, 0xbfe0acd00fe63b97ull, 0x400d03cf63b6e19full, 0x40240926e70949aeull,
    0x1a56e1fc2f8f359ull, 0x7ff0000000000000ull, 0x3ddb7cdfd9d7bdbbull, 0x7fe3e21a464507f9ull,
    0xfff0000000000000ull, 0x3fb9a487337b59b3ull, 0x48e3494a9b171bf5ull, 0x7ff0000000000000ull,
    0xfff0000000000000ull, NAN_BITS, 0x1ull, 0x7ff0000000000000ull,
    0x3ff2cd9fc44eb982ull, 0x3ff2cd9fc44eb984ull, 0x7ff0000000000000ull, 0x3f0a36e2eb4b2cc6ull,
    0x4074c91efc453b37ull, 0xc0183368cdb0b6d3ull, 0x40183368cdb0b6d3ull, 0x3fe0acd00fe63b96ull,
    0x413857b86e1fde79ull, 0xc0ee3d4af32d12e2ull, 0x4181b1da0698a3c9ull, 0xc109a2dcae5e665bull,
    0xc0faa58e491b26b7ull, 0x40cce691e61af47aull, 0x0ull, 0x80000000ull,
    0x3f966cfeull, 0xbf966cfeull, 0x3f056680ull, 0xbf056680ull,
    0x40681e7bull, 0x41204937ull, 0x0ull, 0x7f800000ull,
    0x2edbe6ffull, 0x7f800000ull, 0xff800000ull, 0x3dcd243aull,
    0x7f800000ull, 0x7f800000ull, 0xff800000ull, NAN_BITS,
    0x0ull, 0x7f800000ull, 0x3f966cfeull, 0x3f966cfeull,
    0x7f800000ull, 0x3851b717ull, 0x43a648f8ull, 0xc0c19b46ull,
    0x40c19b46ull, 0x3f056680ull, 0xc7bb3190ull, 0xc5af0476ull,
    0xc2248fbbull, 0x4571a452ull, 0xca4a95aaull, 0x44ceffe6ull,
    0x0ull, 0x8000000000000000ull, 0x3fe85efab514f394ull, 0xbfe85efab514f394ull,
    0x3fdd9353d7568af3ull, 0xbfdd9353d7568af3ull, 0x3feed9505e1bc3d4ull, 0x3fefd77d111a0b00ull,
    0x1a56e1fc2f8f359ull, 0x3ff0000000000000ull, 0x3ddb7cdfd9d7bdbbull, 0x3ff0000000000000ull,
    0xbff0000000000000ull, 0x3fb983d7795f413aull, 0x3ff0000000000000ull, 0x3ff0000000000000ull,
    0xbff0000000000000ull, NAN_BITS, 0x1ull, 0x3ff0000000000000ull,
    0x3fe85efab514f394ull, 0x3fe85efab514f395ull, 0x3ff0000000000000ull, 0x3f0a36e2eabe6ffaull,
    0x3feffff684fec9b9ull, 0xbfef9258260a71c2ull, 0x3fef9258260a71c2ull, 0x3fdd9353d7568af3ull,
    0xbfeffb8ed18f237eull, 0xbfeffa012d2f2412ull, 0x3fef53795c18ca1full, 0xbfe7b4a4b6999995ull,
    0xbfefff2de2648e52ull, 0xbfef9b4b54e0d94cull, 0x0ull, 0x80000000ull,
    0x3f42f7d6ull, 0xbf42f7d6ull, 0x3eec9a9full, 0xbeec9a9full,
    0x3f76ca83ull, 0x3f7ebbe9ull, 0x0ull, 0x3f800000ull,
    0x2edbe6ffull, 0x3f800000ull, 0xbf800000ull, 0x3dcc1ebcull,
    0x3f800000ull, 0x3f800000ull, 0xbf800000ull, NAN_BITS,
    0x0ull, 0x3f800000ull, 0x3f42f7d6ull, 0x3f42f7d6ull,
    0x3f800000ull, 0x3851b717ull, 0x3f7fffb4ull, 0xbf7c92c1ull,
    0x3f7c92c1ull, 0x3eec9a9full, 0x3f7996caull, 0x3f7fe682ull,
    0xbf7fbd34ull, 0xbf7fc9b1ull, 0xbf1e381aull, 0x3f602e0bull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x4005bf0a8b145769ull, 0x3fd78b56362cef38ull,
    0x3ffa61298e1e069cull, 0x3fe368b2fc6f960aull, 0x401d8e64b8d4ddaeull, 0x403415e5bf6fb106ull,
    0x3ff0000000000000ull, 0x7ff0000000000000ull, 0x3ff000000006df38ull, 0x7ff0000000000000ull,
    0x1ull, 0x3ff1aec7b35a00d4ull, 0x48f3494a9b171bf5ull, 0x7ff0000000000000ull,
    0x0ull, NAN_BITS, 0x3ff0000000000000ull, 0x7ff0000000000000ull,
    0x4005bf0a8b145769ull, 0x4005bf0a8b14576bull, 0x7ff0000000000000ull, 0x3ff000346e1bbcd2ull,
    0x4084c92210816c89ull, 0x3fb50385c094f425ull, 0x40285d6fd931e0bbull, 0x3ffa61298e1e069bull,
    0x40437bb883e2691full, 0x3db6497a6897382full, 0x407d4a093a3f2cd1ull, 0x3fd9e49a581194afull,
    0x3f28520f4461d501ull, 0x4105cb25162538c4ull, 0x3f800000ull, 0x3f800000ull,
    0x402df854ull, 0x3ebc5ab2ull, 0x3fd3094cull, 0x3f1b4598ull,
    0x40ec7326ull, 0x41a0af2eull, 0x3f800000ull, 0x7f800000ull,
    0x3f800000ull, 0x7f800000ull, 0x0ull, 0x3f8d763eull,
    0x7f800000ull, 0x7f800000ull, 0x0ull, NAN_BITS,
    0x3f800000ull, 0x7f800000ull, 0x402df854ull, 0x402df854ull,
    0x7f800000ull, 0x3f8001a3ull, 0x44264911ull, 0x3da81c2eull,
    0x4142eb7full, 0x3fd3094cull, 0x2719c300ull, 0x202a6fc9ull,
    0x35b0f0c0ull, 0x43999c1dull, 0x2a10800cull, 0x470a3268ull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x4000000000000000ull, 0x3fe0000000000000ull,
    0x3ff6a09e667f3bcdull, 0x3fe6a09e667f3bcdull, 0x4010000000000000ull, 0x4020000000000000ull,
    0x3ff0000000000000ull, 0x7ff0000000000000ull, 0x3ff000000004c366ull, 0x6c50000000000000ull,
    0x1160000000000000ull, 0x3ff125fbee250664ull, 0x4630000000000000ull, 0x7ff0000000000000ull,
    0x0ull, NAN_BITS, 0x3ff0000000000000ull, 0x7ff0000000000000ull,
    0x3fffffffffffffffull, 0x4000000000000001ull, 0x7ff0000000000000ull, 0x3ff00024576cd939ull,
    0x4056a09e667f3bcdull, 0x3fc6a09e667f3bcdull, 0x4016a09e667f3bcdull, 0x3ff6a09e667f3bccull,
    0x3fa87f8e6df5efb2ull, 0x3e42754bac2b36cbull, 0x4297219b557550cfull, 0x3e57b5ce2fc4662eull,
    0x3da8403e5727128bull, 0x3fd16a06d4967cd6ull, 0x3f800000ull, 0x3f800000ull,
    0x40000000ull, 0x3f000000ull, 0x3fb504f3ull, 0x3f3504f3ull,
    0x40800000ull, 0x41000000ull, 0x3f800000ull, 0x7f800000ull,
    0x3f800000ull, 0x7f800000ull, 0x0ull, 0x3f892fdfull,
    0x71800000ull, 0x7f800000ull, 0x0ull, NAN_BITS,
    0x3f800000ull, 0x7f800000ull, 0x40000000ull, 0x40000000ull,
    0x7f800000ull, 0x3f800123ull, 0x42b504f3ull, 0x3e3504f3ull,
    0x40b504f3ull, 0x3fb504f3ull, 0x38df4053ull, 0x51eb37eaull,
    0x43809b8cull, 0x4cb59b2cull, 0x2fa4ea27ull, 0x31afde82ull,
    0x0ull, 0x8000000000000000ull, 0x3ffb7e151628aed3ull, 0xbfe43a54e4e98864ull,
    0x3fe4c2531c3c0d38ull, 0xbfd92e9a0720d3ecull, 0x40198e64b8d4ddaeull, 0x403315e5bf6fb106ull,
    0x1a56e1fc2f8f359ull, 0x7ff0000000000000ull, 0x3ddb7cdfd9dda4e3ull, 0x7ff0000000000000ull,
    0xbff0000000000000ull, 0x3fbaec7b35a00d3aull, 0x48f3494a9b171bf5ull, 0x7ff0000000000000ull,
    0xbff0000000000000ull, NAN_BITS, 0x1ull, 0x7ff0000000000000ull,
    0x3ffb7e151628aed1ull, 0x3ffb7e151628aed5ull, 0x7ff0000000000000ull, 0x3f0a370dde68f14eull,
    0x4084c12210816c89ull, 0xbfed5f8f47ed617bull, 0x40265d6fd931e0bbull, 0x3fe4c2531c3c0d37ull,
    0x4055bcf5a86d54c1ull, 0xbfedb9c7dc82a3e1ull, 0xbfeaf70fb09c9f98ull, 0x40364a5b76aef920ull,
    0x400cedb1873a030aull, 0x40541ec243b15d61ull, 0x0ull, 0x80000000ull,
    0x3fdbf0a9ull, 0xbf21d2a7ull, 0x3f261299ull, 0xbec974d0ull,
    0x40cc7326ull, 0x4198af2eull, 0x0ull, 0x7f800000ull,
    0x2edbe6ffull, 0x7f800000ull, 0xbf800000ull, 0x3dd763daull,
    0x7f800000ull, 0x7f800000ull, 0xbf800000ull, NAN_BITS,
    0x0ull, 0x7f800000ull, 0x3fdbf0a9ull, 0x3fdbf0a9ull,
    0x7f800000ull, 0x3851b86full, 0x44260911ull, 0xbf6afc7aull,
    0x4132eb7full, 0x3f261299ull, 0xbf7b422full, 0x421028c7ull,
    0x3f9270d8ull, 0xbee9a04aull, 0x40d8ea0cull, 0x4112e8b3ull,
    0xfff0000000000000ull, 0xfff0000000000000ull, 0x0ull, NAN_BITS,
    0xbfe62e42fefa39efull, NAN_BITS, 0x3fe62e42fefa39efull, 0x3ff193ea7aad030bull,
    0xc085963447f87fb5ull, 0x4085963447f87fb5ull, 0xc037069e2aa2aa5bull, 0x401a42d4d1ff8154ull,
    NAN_BITS, 0xc0026bb1bbb55515ull, 0x40126bb1bbb55516ull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, 0xc0874385446d71c3ull, 0x40862e42fefa39efull,
    0xbca0000000000000ull, 0x3cafffffffffffffull, 0x40277281cad8a844ull, 0xc023ce95eba4f8b4ull,
    0x3ffdf2e6d6e5fbaaull, NAN_BITS, 0x3fed5240f0e0e078ull, 0xbfe62e42fefa39f0ull,
    0x4026d8f6f3918de8ull, 0x4021f05fd422c0f4ull, 0x402068496f6f2d8full, 0x40238f20995fe51eull,
    0x4026088c3dc393b1ull, 0x4026b955139dd390ull, 0xff800000ull, 0xff800000ull,
    0x0ull, NAN_BITS, 0xbf317218ull, NAN_BITS,
    0x3f317218ull, 0x3f8c9f54ull, 0xff800000ull, 0x7f800000ull,
    0xc1b834f1ull, 0x40d216a7ull, NAN_BITS, 0xc0135d8eull,
    0x40935d8eull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    0xff800000ull, 0x7f800000ull, 0x0ull, 0x0ull,
    0x413b940eull, 0xc11e74afull, 0x3fef9737ull, NAN_BITS,
    0x3f6a9208ull, 0xbf317218ull, 0x412dcb03ull, 0x412f87deull,
    0x4107d19full, 0x412952b8ull, 0x41337aadull, 0x4127e56full,
    0xfff0000000000000ull, 0xfff0000000000000ull, 0x0ull, NAN_BITS,
    0xbfd34413509f79ffull, NAN_BITS, 0x3fd34413509f79ffull, 0x3fde8927964fd5fdull,
    0xc072c00000000000ull, 0x4072c00000000000ull, 0xc024000000000000ull, 0x4006cf608981902aull,
    NAN_BITS, 0xbff0000000000000ull, 0x4000000000000000ull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, 0xc07434e6420f4374ull, 0x40734413509f79ffull,
    0xbc8bcb7b1526e50full, 0x3c9bcb7b1526e50dull, 0x40145db61a282512ull, 0xc01134413509f7a0ull,
    0x3fea0362df28679full, NAN_BITS, 0x3fd977d95ec10c02ull, 0xbfd34413509f7a00ull,
    0x4010ad73df0264e2ull, 0x40118d4d4d34ae38ull, 0x4013b4c1bc7947eaull, 0x401339920a48e6d7ull,
    0x401276c23e5fe7caull, 0x40119416b7e3891full, 0xff800000ull, 0xff800000ull,
    0x0ull, NAN_BITS, 0xbe9a209bull, NAN_BITS,
    0x3e9a209bull, 0x3ef4493dull, 0xff800000ull, 0x7f800000ull,
    0xc1200000ull, 0x40367b04ull, NAN_BITS, 0xbf800000ull,
    0x40000000ull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    0xff800000ull, 0x7f800000ull, 0x0ull, 0x0ull,
    0x40a2edb1ull, 0xc089a20aull, 0x3f501b17ull, NAN_BITS,
    0x3ecbbecbull, 0xbe9a209bull, 0x409113a3ull, 0x4095b261ull,
    0x409e21ffull, 0x409f9febull, 0x401a74d6ull, 0x4085bfa7ull,
    0xfff0000000000000ull, 0xfff0000000000000ull, 0x0ull, NAN_BITS,
    0xbff0000000000000ull, NAN_BITS, 0x3ff0000000000000ull, 0x3ff95c01a39fbd68ull,
    0xc08f24a09f1a8b89ull, 0x408f24a09f1a8b89ull, 0xc0409c1165ec0627ull, 0x4022f17f69e84b95ull,
    NAN_BITS, 0xc00a934f0979a371ull, 0x401a934f0979a371ull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, 0xc090c80000000000ull, 0x4090000000000000ull,
    0xbca71547652b82feull, 0x3cb71547652b82fdull, 0x4030e9e4bf2a1cb2ull, 0xc02c934f0979a371ull,
    0x40059a802391e233ull, NAN_BITS, 0x3ff5269e12f346e3ull, 0xbff0000000000001ull,
    0x403007afce331c18ull, 0x402f568dbbcd9a19ull, 0x402b1bd2a63ba923ull, 0x40306adbed769f67ull,
    0x4030577c72b2391eull, 0x402d28d98279f0b9ull, 0xff800000ull, 0xff800000ull,
    0x0ull, NAN_BITS, 0xbf800000ull, NAN_BITS,
    0x3f800000ull, 0x3fcae00dull, 0xff800000ull, 0x7f800000ull,
    0xc204e08bull, 0x41178bfbull, NAN_BITS, 0xc0549a78ull,
    0x40d49a78ull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    0xff800000ull, 0x7f800000ull, 0x0ull, 0x0ull,
    0x41874f26ull, 0xc1649a78ull, 0x402cd401ull, NAN_BITS,
    0x3fa934f1ull, 0xbf800000ull, 0x4179171full, 0x41395b4eull,
    0x417c5afcull, 0x4183ab53ull, 0x41627e8dull, 0x415fe9b1ull,
    0x0ull, 0x8000000000000000ull, 0x3fe62e42fefa39efull, 0xfff0000000000000ull,
    0x3fd9f323ecbf984cull, 0xbfe62e42fefa39efull, 0x3ff193ea7aad030bull, 0x3ff62e42fefa39efull,
    0x1a56e1fc2f8f359ull, 0x4085963447f87fb5ull, 0x3ddb7cdfd9d1d693ull, 0x401a4445c70632f8ull,
    NAN_BITS, 0x3fb8663f793c46c7ull, 0x401275e2271bba31ull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, 0x1ull, 0x40862e42fefa39efull,
    0x3fe62e42fefa39efull, 0x3fe62e42fefa39f0ull, 0x40277282daa2d8a9ull, 0x3f0a36b7f85c5118ull,
    0x40001e85798eb9a3ull, NAN_BITS, 0x3ff40b512eb53d60ull, 0x3fd9f323ecbf984bull,
    0x400d8f9fc46955b9ull, 0x400d2a55b0676456ull, 0x4010a240266206a4ull, 0x400cc7e714182b2dull,
    0x400f6f4f729208c8ull, 0x400671a0edd24bfeull, 0x0ull, 0x80000000ull,
    0x3f317218ull, 0xff800000ull, 0x3ecf991full, 0xbf317218ull,
    0x3f8c9f54ull, 0x3fb17218ull, 0x0ull, 0x7f800000ull,
    0x2edbe6ffull, 0x40d2222eull, NAN_BITS, 0x3dc331fcull,
    0x4093af11ull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    0x0ull, 0x7f800000ull, 0x3f317218ull, 0x3f317218ull,
    0x413b9417ull, 0x3851b5bfull, 0x4000f42cull, NAN_BITS,
    0x3fa05a89ull, 0x3ecf991full, 0x406ef2a0ull, 0x4082417aull,
    0x40784ca0ull, 0x40872512ull, 0x408991c6ull, 0x4083fd36ull,
    0x0ull, 0x8000000000000000ull, 0x3ff0000000000000ull, 0xbff0000000000000ull,
    0x3fe965fea53d6e3dull, 0xbfe965fea53d6e3dull, 0x3ff428a2f98d728bull, 0x3ff7137449123ef6ull,
    0x2b2bff2ee48e0530ull, 0x54b249ad2594c37dull, 0x3f3e6b4b396428e8ull, 0x4021d79d3987923aull,
    0xc0222177e0163f6eull, 0x3fddb4c7760bcff3ull, 0x401290fca9c761f8ull, 0x7ff0000000000000ull,
    0xfff0000000000000ull, NAN_BITS, 0x2990000000000000ull, 0x554428a2f98d728bull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x4048e58dab7da808ull, 0x3fa2dcbbd814f685ull,
    0x3ffddc2ecf33e1b5ull, 0xbff5b7209557b0eeull, 0x3ff5b7209557b0eeull, 0x3fe965fea53d6e3cull,
    0x4019260a771de358ull, 0xc000d32dfd7dc248ull, 0xc0154708a27a4d8aull, 0x401df3ba5bb03a27ull,
    0x402125c716a2f494ull, 0xc02162b97dcc85adull, 0x0ull, 0x80000000ull,
    0x3f800000ull, 0xbf800000ull, 0x3f4b2ff5ull, 0xbf4b2ff5ull,
    0x3fa14518ull, 0x3fb89ba2ull, 0x0ull, 0x7f800000ull,
    0x39f35a5aull, 0x410ebceaull, 0xc1110bbfull, 0x3eeda63cull,
    0x409487e5ull, 0x7f800000ull, 0xff800000ull, NAN_BITS,
    0x0ull, 0x7f800000ull, 0x3f800000ull, 0x3f800000ull,
    0x42472c6dull, 0x3d16e5dfull, 0x3feee176ull, 0xbfadb905ull,
    0x3fadb905ull, 0x3f4b2ff5ull, 0x40aa8633ull, 0x4109754full,
    0x41153c74ull, 0x400e1fb6ull, 0xc0d97e8bull, 0x4114e283ull,
    0x0ull, 0x8000000000000000ull, 0x3ff0000000000000ull, NAN_BITS,
    0x3fe6a09e667f3bcdull, NAN_BITS, 0x3ff6a09e667f3bcdull, 0x3ffbb67ae8584caaull,
    0x20ca2fe76a3f9475ull, 0x5f138d352e5096afull, 0x3ee4f8b588e368f1ull, 0x403aa554ccb17776ull,
    NAN_BITS, 0x3fd43d136248490full, 0x4024000000000000ull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, 0x1e60000000000000ull, 0x5fefffffffffffffull,
    0x3fefffffffffffffull, 0x3ff0000000000000ull, 0x4075f5d3b16948f6ull, 0x3f7cf68d4fff04ddull,
    0x400465655f122ff6ull, NAN_BITS, 0x3ff94c583ada5b53ull, 0x3fe6a09e667f3bccull,
    0x403b72eb99bb387bull, 0x402ab539e9c335ffull, 0x403b86f3d0c27815ull, 0x4017ccb0c59ae4c8ull,
    0x403846de0269ad53ull, 0x402a9714fe00df14ull, 0x0ull, 0x80000000ull,
    0x3f800000ull, NAN_BITS, 0x3f3504f3ull, NAN_BITS,
    0x3fb504f3ull, 0x3fddb3d7ull, 0x0ull, 0x7f800000ull,
    0x3727c5acull, 0x41d52aa6ull, NAN_BITS, 0x3ea1e89bull,
    0x41200000ull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    0x0ull, 0x7f800000ull, 0x3f800000ull, 0x3f800000ull,
    0x43afae9eull, 0x3be7b46aull, 0x40232b2bull, NAN_BITS,
    0x3fca62c2ull, 0x3f3504f3ull, 0x416efaa1ull, 0x4135621dull,
    0x4188b26eull, 0x41bb4bbfull, 0x41bc33c5ull, 0x41f87dbeull,
    0x0ull, 0x8000000000000000ull, 0x3feaf767a741088aull, 0xbfeaf767a741088aull,
    0x3fe0a7ef5c18edd2ull, 0xbfe0a7ef5c18edd2ull, 0x3fefd9ae142795e3ull, 0x3fefffd1ac4135faull,
    0x1a82e6d98711d39ull, 0x3ff0000000000000ull, 0x3ddf044332d68160ull, 0x3ff0000000000000ull,
    0xbff0000000000000ull, 0x3fbcca5ea24fb334ull, 0x3ff0000000000000ull, 0x3ff0000000000000ull,
    0xbff0000000000000ull, NAN_BITS, 0x1ull, 0x3ff0000000000000ull,
    0x3feaf767a741088aull, 0x3feaf767a741088cull, 0x3ff0000000000000ull, 0x3f0d946ca57dbab6ull,
    0x3ff0000000000000ull, 0xbfeffcaa8f4c9beaull, 0x3feffcaa8f4c9beaull, 0x3fe0a7ef5c18edd2ull,
    0x3feeb744178672a0ull, 0x3fefff8c91b14920ull, 0x3feffff31ebc4512ull, 0x3fef30609766de5eull,
    0x3fefffffca03ff33ull, 0xbfefe0ac77391908ull, 0x0ull, 0x80000000ull,
    0x3f57bb3dull, 0xbf57bb3dull, 0x3f053f7bull, 0xbf053f7bull,
    0x3f7ecd71ull, 0x3f7ffe8dull, 0x0ull, 0x3f800000ull,
    0x2ef8221aull, 0x3f800000ull, 0xbf800000ull, 0x3de652f5ull,
    0x3f800000ull, 0x3f800000ull, 0xbf800000ull, NAN_BITS,
    0x0ull, 0x3f800000ull, 0x3f57bb3dull, 0x3f57bb3dull,
    0x3f800000ull, 0x386ca365ull, 0x3f800000ull, 0xbf7fe554ull,
    0x3f7fe554ull, 0x3f053f7bull, 0x3f7fc766ull, 0xbf7fbbfbull,
    0x3f7fffffull, 0x3f29bfdbull, 0x3f6d7245ull, 0xbf7ffb8aull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x3fc4226162fbddd6ull, 0x3ffd7bb3d3a08445ull,
    0x3fdeb02147ce245cull, 0x3ff853f7ae0c76e9ull, 0x3f7328f5ec350e65ull, 0x3ef729df65034229ull,
    0x3ff0000000000000ull, 0x0ull, 0x3feffffffff07ddeull, 0x0ull,
    0x4000000000000000ull, 0x3fec66b42bb6099aull, 0x0ull, 0x0ull,
    0x4000000000000000ull, NAN_BITS, 0x3ff0000000000000ull, 0x0ull,
    0x3fc4226162fbddd6ull, 0x3fc4226162fbddd2ull, 0x0ull, 0x3fefff89ae4d6a09ull,
    0x3be6ae172414cebaull, 0x3ffffe5547a64df5ull, 0x3f3aab859b20ac9full, 0x3fdeb02147ce245dull,
    0x3fff8162bec7d019ull, 0x3f64d9e088544eeaull, 0x3ff8edc8a0231170ull, 0x3efb14e068053dffull,
    0x3ffffdf52c03256cull, 0x3db1fcad8c559a99ull, 0x3f800000ull, 0x3f800000ull,
    0x3e21130bull, 0x3febdd9full, 0x3ef5810aull, 0x3fc29fbeull,
    0x3b9947afull, 0x37b94efbull, 0x3f800000ull, 0x0ull,
    0x3f800000ull, 0x0ull, 0x40000000ull, 0x3f6335a1ull,
    0x0ull, 0x0ull, 0x40000000ull, NAN_BITS,
    0x3f800000ull, 0x0ull, 0x3e21130bull, 0x3e21130bull,
    0x0ull, 0x3f7ffc4dull, 0x1f3570b9ull, 0x3ffff2aaull,
    0x39d55c2dull, 0x3ef5810aull, 0x3ffbe8edull, 0x31960126ull,
    0x3fffc79full, 0x3fffffffull, 0x3fd3c1b8ull, 0x2ca98d2bull,
    0x7ff0000000000000ull, 0x7ff0000000000000ull, 0x0ull, 0x7ff0000000000000ull,
    0x3fe250d048e7a1bcull, 0x3ff43f89a3f0edd6ull, 0x0ull, 0x3fe62e42fefa39f0ull,
    0x4085963447f87fb5ull, 0x7ed017f38e7a1ab5ull, 0x4037069e2aa26ae4ull, 0x40aed9f2f87fa6fbull,
    0x7ff0000000000000ull, 0x4002058e35f3deedull, 0x40767225b4879463ull, 0x7ff0000000000000ull,
    0x7ff0000000000000ull, NAN_BITS, 0x40874385446d71c3ull, 0x7ff0000000000000ull,
    0x3c92788cfc6fb61aull, 0xbca2788cfc6fb617ull, 0x4134337e04cfc0d6ull, 0x4023ce92234e64a0ull,
    0x4016a676ab2aa094ull, 0xbfaccbf9f5ed0f20ull, 0x3fd2383e809a67e8ull, 0x3fe250d048e7a1beull,
    0x40566235c33f3643ull, 0x40229eed02343062ull, 0x4053a9658df8d09cull, 0x402515e656d39fa8ull,
    0x405c6dec76bbf231ull, 0x404f39eb903aa0d6ull, 0x7f800000ull, 0x7f800000ull,
    0x0ull, 0x7f800000ull, 0x3f128682ull, 0x3fa1fc4dull,
    0x0ull, 0x3f317218ull, 0x7f800000ull, 0x7f800000ull,
    0x41b834f1ull, 0x4576cf98ull, 0x7f800000ull, 0x40102c72ull,
    0x43b3912eull, 0x7f800000ull, 0x7f800000ull, NAN_BITS,
    0x7f800000ull, 0x7f800000ull, 0x0ull, 0x0ull,
    0x49a19bf0ull, 0x411e7491ull, 0x40b533b5ull, 0xbd665fd0ull,
    0x3e91c1f4ull, 0x3f128682ull, 0x42951157ull, 0x418908e9ull,
    0x4206d26cull, 0x42234699ull, 0x4158b08dull, 0x4301fadeull,
    0x7ff0000000000000ull, 0xfff0000000000000ull, 0x3ff0000000000000ull, NAN_BITS,
    0x3ffc5bf891b4ef6bull, 0xc00c5bf891b4ef6aull, 0x3ff0000000000000ull, 0x4000000000000000ull,
    0x7e37e43c8800759bull, 0x7ff0000000000000ull, 0x4202a05f1ffb61ddull, 0x7ff0000000000000ull,
    NAN_BITS, 0x402306ea7b280d87ull, 0x605166c698cf183bull, 0x7ff0000000000000ull,
    NAN_BITS, NAN_BITS, 0x7ff0000000000000ull, 0x7ff0000000000000ull,
    0x3ff0000000000000ull, 0x3fefffffffffffffull, 0x7ff0000000000000ull, 0x40d387db0fb5703bull,
    0x4071fe2a1911f7d6ull, 0xbfee3ff812e32182ull, 0x3ff544fa6d47b390ull, 0x3ffc5bf891b4ef6cull,
    0x42e1c56d8ca661a4ull, 0x41e2e9b6696342dfull, 0x40f20ab02f636510ull, 0x41a5f23a65057b50ull,
    0x3fefd54b8c1663d0ull, 0x42bd51bf5d4af330ull, 0x7f800000ull, 0xff800000ull,
    0x3f800000ull, NAN_BITS, 0x3fe2dfc5ull, 0xc062dfc5ull,
    0x3f800000ull, 0x40000000ull, 0x7f800000ull, 0x7f800000ull,
    0x501502f9ull, 0x7f800000ull, NAN_BITS, 0x41183754ull,
    0x7f800000ull, 0x7f800000ull, NAN_BITS, NAN_BITS,
    0x7f800000ull, 0x7f800000ull, 0x3f800000ull, 0x3f800000ull,
    0x7f800000ull, 0x469c3ed9ull, 0x438ff151ull, 0xbf71ffc1ull,
    0x3faa27d3ull, 0x3fe2dfc5ull, 0x5ae2e6efull, 0x4b8586f8ull,
    0x4757fcefull, 0x5a0a826eull, 0x40a719ecull, 0x5712d997ull,
    0xfff0000000000000ull, 0xfff0000000000000ull, 0x0ull, 0x0ull,
    0xbff0000000000000ull, 0xbff0000000000000ull, 0x3ff0000000000000ull, 0x3ff0000000000000ull,
    0xc08f280000000000ull, 0x408f200000000000ull, 0xc041000000000000ull, 0x4022000000000000ull,
    0x4022000000000000ull, 0xc010000000000000ull, 0x4018000000000000ull, 0x7ff0000000000000ull,
    0x7ff0000000000000ull, NAN_BITS, 0xc090c80000000000ull, 0x408ff80000000000ull,
    0xbff0000000000000ull, 0x0ull, 0x4030000000000000ull, 0xc02e000000000000ull,
    0x4000000000000000ull, 0x3ff0000000000000ull, 0x3ff0000000000000ull, 0xc000000000000000ull,
    0x402c000000000000ull, 0x402e000000000000ull, 0x402e000000000000ull, 0x4030000000000000ull,
    0x402c000000000000ull, 0x402e000000000000ull, 0x0ull, 0x8000000000000000ull,
    0x3ff0000000000000ull, 0xbff0000000000000ull, 0x3ff0000000000000ull, 0x8000000000000000ull,
    0x4000000000000000ull, 0x4008000000000000ull, 0x3ff0000000000000ull, 0x7e37e43c8800759cull,
    0x3ff0000000000000ull, 0x4086300000000000ull, 0xc087480000000000ull, 0x3ff0000000000000ull,
    0x4059000000000000ull, 0x7ff0000000000000ull, 0xfff0000000000000ull, NAN_BITS,
    0x3ff0000000000000ull, 0x7fefffffffffffffull, 0x3ff0000000000000ull, 0x4000000000000000ull,
    0x40fe241000000000ull, 0x3ff0000000000000ull, 0x401c000000000000ull, 0xc000000000000000ull,
    0x4008000000000000ull, 0x3ff0000000000000ull, 0xc03f000000000000ull, 0xc04c000000000000ull,
    0xc018000000000000ull, 0x4056800000000000ull, 0xc008000000000000ull, 0xc058400000000000ull,
    0x0ull, 0x8000000000000000ull, 0x3ff0000000000000ull, 0xbff0000000000000ull,
    0x0ull, 0xbff0000000000000ull, 0x4000000000000000ull, 0x4008000000000000ull,
    0x0ull, 0x7e37e43c8800759cull, 0x0ull, 0x4086300000000000ull,
    0xc087480000000000ull, 0x0ull, 0x4059000000000000ull, 0x7ff0000000000000ull,
    0xfff0000000000000ull, NAN_BITS, 0x0ull, 0x7fefffffffffffffull,
    0x0ull, 0x3ff0000000000000ull, 0x40fe240000000000ull, 0x0ull,
    0x4018000000000000ull, 0xc008000000000000ull, 0x4000000000000000ull, 0x0ull,
    0x4054800000000000ull, 0x4031000000000000ull, 0xc04f000000000000ull, 0xc053400000000000ull,
    0xc04f000000000000ull, 0x4052400000000000ull, 0x0ull, 0x8000000000000000ull,
    0x3ff0000000000000ull, 0xbff0000000000000ull, 0x3ff0000000000000ull, 0xbff0000000000000ull,
    0x4000000000000000ull, 0x4008000000000000ull, 0x0ull, 0x7e37e43c8800759cull,
    0x0ull, 0x4086300000000000ull, 0xc087480000000000ull, 0x0ull,
    0x4059000000000000ull, 0x7ff0000000000000ull, 0xfff0000000000000ull, NAN_BITS,
    0x0ull, 0x7fefffffffffffffull, 0x3ff0000000000000ull, 0x3ff0000000000000ull,
    0x40fe241000000000ull, 0x0ull, 0x401c000000000000ull, 0xc008000000000000ull,
    0x4008000000000000ull, 0x0ull, 0xc040000000000000ull, 0xc02c000000000000ull,
    0xc045000000000000ull, 0x4051c00000000000ull, 0x4031000000000000ull, 0x402c000000000000ull,
    0x0ull, 0x8000000000000000ull, 0x3ff0000000000000ull, 0xbff0000000000000ull,
    0x0ull, 0x8000000000000000ull, 0x4000000000000000ull, 0x4008000000000000ull,
    0x0ull, 0x7e37e43c8800759cull, 0x0ull, 0x4086300000000000ull,
    0xc087480000000000ull, 0x0ull, 0x4059000000000000ull, 0x7ff0000000000000ull,
    0xfff0000000000000ull, NAN_BITS, 0x0ull, 0x7fefffffffffffffull,
    0x0ull, 0x3ff0000000000000ull, 0x40fe240000000000ull, 0x0ull,
    0x4018000000000000ull, 0xc000000000000000ull, 0x4000000000000000ull, 0x0ull,
    0x4041000000000000ull, 0x4052c00000000000ull, 0xc049800000000000ull, 0x4053c00000000000ull,
    0x4056400000000000ull, 0xc043800000000000ull, 0x0ull, 0x8000000000000000ull,
    0x3ff0000000000000ull, 0xbff0000000000000ull, 0x0ull, 0x8000000000000000ull,
    0x4000000000000000ull, 0x4008000000000000ull, 0x0ull, 0x7e37e43c8800759cull,
    0x0ull, 0x4086300000000000ull, 0xc087480000000000ull, 0x0ull,
    0x4059000000000000ull, 0x7ff0000000000000ull, 0xfff0000000000000ull, NAN_BITS,
    0x0ull, 0x7fefffffffffffffull, 0x3ff0000000000000ull, 0x3ff0000000000000ull,
    0x40fe241000000000ull, 0x0ull, 0x4018000000000000ull, 0xc000000000000000ull,
    0x4000000000000000ull, 0x0ull, 0xc054c00000000000ull, 0xc03b000000000000ull,
    0x404e000000000000ull, 0xc03d000000000000ull, 0x402e000000000000ull, 0xc053000000000000ull,
    0x0ull, 0x8000000000000000ull, 0x3ff0000000000000ull, 0xbff0000000000000ull,
    0x0ull, 0x8000000000000000ull, 0x4000000000000000ull, 0x4008000000000000ull,
    0x0ull, 0x7e37e43c8800759cull, 0x0ull, 0x4086300000000000ull,
    0xc087480000000000ull, 0x0ull, 0x4059000000000000ull, 0x7ff0000000000000ull,
    0xfff0000000000000ull, NAN_BITS, 0x0ull, 0x7fefffffffffffffull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x40fe241000000000ull, 0x0ull,
    0x4018000000000000ull, 0xc000000000000000ull, 0x4000000000000000ull, 0x0ull,
    0xc04b000000000000ull, 0xc050000000000000ull, 0xc038000000000000ull, 0x4054000000000000ull,
    0x4036000000000000ull, 0x4058400000000000ull, 0x0ull, 0x0ull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0x3fe0000000000000ull, 0x3fe0000000000000ull,
    0x4000000000000000ull, 0x4008000000000000ull, 0x1a56e1fc2f8f359ull, 0x7e37e43c8800759cull,
    0x3ddb7cdfd9d7bdbbull, 0x4086300000000000ull, 0x4087480000000000ull, 0x3fb999999999999aull,
    0x4059000000000000ull, 0x7ff0000000000000ull, 0x7ff0000000000000ull, NAN_BITS,
    0x1ull, 0x7fefffffffffffffull, 0x3fefffffffffffffull, 0x3ff0000000000001ull,
    0x40fe240c9fbe76c9ull, 0x3f0a36e2eb1c432dull, 0x401a000000000000ull, 0x4004000000000000ull,
    0x4004000000000000ull, 0x3fdfffffffffffffull, 0x40538a895afab0f4ull, 0x404fda85b0a7167full,
    0x40232ea6105844f8ull, 0x4050ff32929f7c7eull, 0x403d1f78b2704b98ull, 0x404dd84f9e2057f3ull,
    0x400921fb54442d18ull, 0x8000000000000000ull, NAN_BITS, 0xbfc38a03609b6545ull,
    0x40056c6e7397f5aeull, 0xbff921fb54366ea8ull, NAN_BITS, 0x3fdbac91a9a723edull,
    0x400921fb54442d18ull, 0x3ff921fb54442d18ull, NAN_BITS, 0x3ff8fc7bf5395187ull,
    0xbff9277ad0192634ull, 0x3ff921fb53ff74e9ull, NAN_BITS, 0x3ff921fb54442d18ull,
    0xbff921fb54442d18ull, NAN_BITS, NAN_BITS, 0x3ff921fb54442d18ull,
    0x4002d97c7f3321d2ull, 0x3ff921fb543d4de0ull, NAN_BITS, 0x3ee021c6b8100692ull,
    0x3ffb933bc05799c1ull, 0xbff921fb54416d68ull, NAN_BITS, 0x3fb3a7529a4179c9ull,
    0x3fe78b4ec9967e60ull, 0x3ffd83362c8076e6ull, 0x40064c4e6a23b6ecull, 0xc0056a4c99b51db1ull,
    0xbfdb0b9104d4d99cull, 0x3fbf50896bdbe86bull, 0x40490fdaull, 0x80000000ull,
    NAN_BITS, 0xbe1c501bull, 0x402b6374ull, 0xbfc90fdbull,
    NAN_BITS, 0x3edd648dull, 0x40490fdaull, 0x3fc90fdbull,
    NAN_BITS, 0x3fc7e3e0ull, 0xbfc93bd7ull, 0x3fc90fdbull,
    NAN_BITS, 0x3fc90fdbull, 0xbfc90fdbull, NAN_BITS,
    NAN_BITS, 0x3fc90fdbull, 0x4016cbe4ull, 0x3fc90fdbull,
    NAN_BITS, 0x37010e36ull, 0x3fdc99deull, 0xbfc90fdbull,
    NAN_BITS, 0x3d9d3a95ull, 0xc0228776ull, 0x40209b21ull,
    0x3fb95bb7ull, 0xbefac2b5ull, 0xbfb3fa76ull, 0xc02bbe0eull,
    0x7ff0000000000000ull, 0x0ull, 0x3ff0000000000000ull, NAN_BITS,
    0x4000000000000000ull, NAN_BITS, NAN_BITS, 0x4093baa8ffe8dc94ull,
    0x7e37e43c8800759bull, 0x3ff00000128af934ull, NAN_BITS, 0x43c7af4e4f3ba5daull,
    0xbf55fdf0317b5c6full, 0x3fefffffffe05a80ull, NAN_BITS, 0x7ff0000000000000ull,
    0x8000000000000000ull, NAN_BITS, NAN_BITS, 0x7ff0000000000000ull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, NAN_BITS, 0x3a2181d2597d005eull,
    0x3fc3b13b13b13b14ull, NAN_BITS, NAN_BITS, 0x3f86a09e667f3bc8ull,
    0x42a04a82e181b027ull, 0x3ee0259dd5d36b95ull, 0x3fbb50bf4b21a2c3ull, 0x3efded8517956da5ull,
    0x3f85c7de9975deadull, 0x3f9cc96b4cf9e7d0ull, 0x7f800000ull, 0x0ull,
    0x3f800000ull, NAN_BITS, 0x40000000ull, NAN_BITS,
    NAN_BITS, 0x449dd548ull, 0x7f800000ull, 0x7f800000ull,
    NAN_BITS, 0x5e3d7a72ull, 0xbaafef82ull, 0x3f800000ull,
    NAN_BITS, 0x7f800000ull, 0x80000000ull, NAN_BITS,
    NAN_BITS, 0x7f800000ull, 0x3f800000ull, 0x3f800000ull,
    NAN_BITS, 0x110c0e91ull, 0x3e1d89d9ull, NAN_BITS,
    NAN_BITS, 0x3c3504f3ull, 0x343df76bull, 0x29ea84f0ull,
    0x46198947ull, 0x3194702cull, 0x3cfc08c5ull, 0x2a6dc02full,
    0x3ff0000000000000ull, 0x3ddb7cdfd9d7bdbbull, NAN_BITS, 0x401a4e4efeda34deull,
    0x3ff1e3779b97f4a8ull, 0x3fe0000000000000ull, NAN_BITS, 0x401ca2b9714180f7ull,
    0x3ff0000000000000ull, 0x7e37e43c8800759cull, NAN_BITS, 0x4086303cef16556aull,
    0x408748015fdef8b5ull, 0x3fb999999999999aull, NAN_BITS, 0x7ff0000000000000ull,
    0x7ff0000000000000ull, NAN_BITS, NAN_BITS, 0x7fefffffffffffffull,
    0x3ff6a09e667f3bccull, 0x3ff0000000000001ull, NAN_BITS, 0x401a000000034dc7ull,
    0x401a4e4efeda34deull, 0x4004000000000000ull, NAN_BITS, 0x401a13a9cb996651ull,
    0x405899c9e8c9ebf2ull, 0x4051882ff2f3486aull, 0x405a212dc36017a4ull, 0x405b97aa4addfa31ull,
    0x403f2b72afc5ae11ull, 0x4059fce0940901bbull, 0x3f800000ull, 0x2edbe6ffull,
    NAN_BITS, 0x40d27278ull, 0x3f8f1bbdull, 0x3f000000ull,
    NAN_BITS, 0x40e515ccull, 0x3f800000ull, 0x7f800000ull,
    NAN_BITS, 0x443181e7ull, 0x443a400bull, 0x3dcccccdull,
    NAN_BITS, 0x7f800000ull, 0x7f800000ull, NAN_BITS,
    NAN_BITS, 0x7f800000ull, 0x3fb504f3ull, 0x3f800000ull,
    NAN_BITS, 0x40d00000ull, 0x40d27278ull, 0x40200000ull,
    NAN_BITS, 0x40d09d4eull, 0x4306fac7ull, 0x42c1e955ull,
    0x41ef606dull, 0x42d59c31ull, 0x42ffc16eull, 0x42b9bc01ull,
    0x0ull, 0x8000000000000000ull, NAN_BITS, 0xbff0000000000000ull,
    0x3fe0000000000000ull, 0xbddb7cdf85d5f7bbull, NAN_BITS, 0x4008000000000000ull,
    0x1a56e1fc2f8f359ull, 0x3dce1bb03961d662ull, NAN_BITS, 0x3ff8000000000000ull,
    0x8000000000000000ull, 0x3c4198e400000000ull, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, NAN_BITS, 0x4004000000000000ull,
    0x3fefffffffffffffull, 0x3caabfe3a0000000ull, NAN_BITS, 0x3f0a36e2eb1c432dull,
    0x3fe0000000000000ull, 0xbddb7cde35cedfbbull, NAN_BITS, 0x3fdfffffffffffffull,
    0x3fd8771798da207aull, 0xc01d98f55d8d8f90ull, 0xc022ff00368e5090ull, 0x4012baf9ae5bc238ull,
    0x400d9f06768b807cull, 0x3fff96e21e92e4f8ull, 0x0ull, 0x80000000ull,
    NAN_BITS, 0xbf800000ull, 0x3f000000ull, 0xadd59af4ull,
    NAN_BITS, 0x40400000ull, 0x0ull, NAN_BITS,
    NAN_BITS, 0x3fc00000ull, 0x80000000ull, 0x2e71c602ull,
    NAN_BITS, NAN_BITS, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x0ull, 0x2e559af4ull,
    NAN_BITS, 0x3851b717ull, 0x3f000000ull, 0xadbc6ac8ull,
    NAN_BITS, 0x3f000000ull, 0x3fc69347ull, 0x3f7e0708ull,
    0xbf135000ull, 0x40c2b188ull, 0xbfbd8654ull, 0xc0b795e2ull,
    0x0ull, 0x8000000000000000ull, NAN_BITS, 0xbff0000000000000ull,
    0x3fe0000000000000ull, 0x3c75007180000000ull, NAN_BITS, 0x4008000000000000ull,
    0x1a56e1fc2f8f359ull, 0xbdc8de0f7a4da514ull, NAN_BITS, 0x3ff8000000000000ull,
    0x8000000000000000ull, 0x3c4198e400000000ull, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, NAN_BITS, 0x4004000000000000ull,
    0xbca0000000000000ull, 0x3caabfe3a0000000ull, NAN_BITS, 0x3f0a36e2eb1c432dull,
    0x3fe0000000000000ull, 0x3c9a408de0000000ull, NAN_BITS, 0x3fdfffffffffffffull,
    0x3fb861dd0da0998cull, 0xbfdb1a9baecfd4c0ull, 0xc000188ba2c2d210ull, 0x3fd5a17f8859eb00ull,
    0x3fe03d6080d24670ull, 0x3ff24f3b98c55986ull, 0x0ull, 0x80000000ull,
    NAN_BITS, 0xbf800000ull, 0x3f000000ull, 0xadd59af4ull,
    NAN_BITS, 0x40400000ull, 0x0ull, NAN_BITS,
    NAN_BITS, 0x3fc00000ull, 0x80000000ull, 0xae4607fcull,
    NAN_BITS, NAN_BITS, NAN_BITS, NAN_BITS,
    NAN_BITS, NAN_BITS, 0x0ull, 0x2e559af4ull,
    NAN_BITS, 0x3851b717ull, 0x3f000000ull, 0xadbc6ac8ull,
    NAN_BITS, 0x3f000000ull, 0xbd9fa1e0ull, 0x3fd26128ull,
    0x406ed574ull, 0xbf20c56cull, 0xbfe0df40ull, 0x3f7e8400ull,
    0x3ff0000000000000ull, 0x0ull, NAN_BITS, 0x0ull,
    0x3ff8000000000000ull, 0x0ull, NAN_BITS, 0x0ull,
    0x3ff0000000000000ull, 0x7e37e43c8800759cull, NAN_BITS, 0x4085fc0000000000ull,
    0x0ull, 0x3fb99999992ba61bull, NAN_BITS, 0x7ff0000000000000ull,
    0x0ull, NAN_BITS, NAN_BITS, 0x7fefffffffffffffull,
    0x4000000000000000ull, 0x3feffffffff24192ull, NAN_BITS, 0x0ull,
    0x401e000000000000ull, 0x0ull, NAN_BITS, 0x0ull,
    0x0ull, 0x4028f5089bcde400ull, 0x0ull, 0x0ull,
    0x401891d6bcebda9cull, 0x0ull, 0x0ull, 0x3ddb7cdfd9d7bdbbull,
    0x3ff0000000000000ull, 0x401a000000000000ull, 0x3fe0000000000000ull, 0x3ddb7cdfd9d7bdbbull,
    0x4000000000000000ull, 0x401a000000000000ull, 0x1a56e1fc2f8f359ull, 0x7e37e43c8800759cull,
    0x3ddb7cdfd9d7bdbbull, 0x4086300000000000ull, 0xbff0000000000000ull, 0x3fb999999999999aull,
    0x4059000000000000ull, 0x7ff0000000000000ull, 0xbff0000000000000ull, 0x3ddb7cdfd9d7bdbbull,
    0x1ull, 0x7fefffffffffffffull, 0x3fefffffffffffffull, 0x3ff0000000000001ull,
    0x40fe240c9fbe76c9ull, 0x401a000000000000ull, 0x401a000000000000ull, 0x3ddb7cdfd9d7bdbbull,
    0x4004000000000000ull, 0x401a000000000000ull, 0x40182ac3a4272c24ull, 0x401c44196e68b820ull,
    0x4020209828f64bbcull, 0x401907448bed5e18ull, 0x40132573e245e642ull, 0x401725a905e9132eull,
    0xbff0000000000000ull, 0x8000000000000000ull, 0x3ff0000000000000ull, 0xbff0000000000000ull,
    0xbff0000000000000ull, 0xbfe0000000000000ull, 0x4000000000000000ull, 0x4008000000000000ull,
    0xbff0000000000000ull, 0x3ddb7cdfd9d7bdbbull, 0x3ddb7cdfd9d7bdbbull, 0x401a000000000000ull,
    0xc087480000000000ull, 0x3ddb7cdfd9d7bdbbull, 0x4059000000000000ull, 0x401a000000000000ull,
    0xfff0000000000000ull, 0x3ddb7cdfd9d7bdbbull, 0x1ull, 0x401a000000000000ull,
    0xbff0000000000000ull, 0x3ddb7cdfd9d7bdbbull, 0x40fe240c9fbe76c9ull, 0x3f0a36e2eb1c432dull,
    0xbff0000000000000ull, 0xc004000000000000ull, 0x4004000000000000ull, 0x3fdfffffffffffffull,
    0x400b014e73576d20ull, 0x401f2a4ec636d948ull, 0x400a92c3853c5c20ull, 0x40151797a2d5c7f4ull,
    0xc020df67197a7d84ull, 0xc019b4b17649961bull, 0x8000000000000000ull, 0x0ull,
    0x3ff0000000000000ull, 0x3ff0000000000000ull, 0xbfe0000000000000ull, 0x3fe0000000000000ull,
    0x4000000000000000ull, 0x4008000000000000ull, 0x81a56e1fc2f8f359ull, 0x7e37e43c8800759cull,
    0x3ddb7cdfd9d7bdbbull, 0x4086300000000000ull, 0xc087480000000000ull, 0x3fb999999999999aull,
    0x4059000000000000ull, 0x7ff0000000000000ull, 0xfff0000000000000ull, NAN_BITS,
    0x1ull, 0x7fefffffffffffffull, 0xbfefffffffffffffull, 0x3ff0000000000001ull,
    0x40fe240c9fbe76c9ull, 0x3f0a36e2eb1c432dull, 0xc01a000000000000ull, 0x4004000000000000ull,
    0x4004000000000000ull, 0x3fdfffffffffffffull, 0xc01675223305a015ull, 0x401271686fd53636ull,
    0x4023e990385931ebull, 0x4001654c48174b30ull, 0x400ae71d02a7e1a0ull, 0xc01b771260c2b164ull,
    0x8000000000000001ull, 0x1ull, NAN_BITS, 0xbfefffffffffffffull,
    0x3fdfffffffffffffull, 0xbfdfffffffffffffull, NAN_BITS, 0x4008000000000001ull,
    0x1a56e1fc2f8f358ull, 0x7e37e43c8800759bull, NAN_BITS, 0x40862fffffffffffull,
    0xc08747ffffffffffull, 0x3fb9999999999999ull, NAN_BITS, 0x7fefffffffffffffull,
    0xffefffffffffffffull, NAN_BITS, NAN_BITS, 0x7feffffffffffffeull,
    0x3feffffffffffffeull, 0x3ff0000000000000ull, NAN_BITS, 0x3f0a36e2eb1c432eull,
    0x4019ffffffffffffull, 0xc003ffffffffffffull, NAN_BITS, 0x3fe0000000000000ull,
    0x40208205febea95bull, 0xc021dcf5e54a6dc8ull, 0x3ff844b34fc63107ull, 0x3fe4003df7a360cfull,
    0xbfd4f27477128781ull, 0x40226482a0ff8331ull, 0xc010536aad6d70dfull, 0x4040ef373c4977c9ull,
    0x40487cdf4428854cull, 0x401297f182b03d50ull, 0xc02b412f72f5e921ull, 0x402d481912463602ull,
    0x3ea16f7010dcc288ull, 0x3ea16f7010dcc288ull, 0x3eb8d96ab290d88eull, 0x3eb8d96ab290d88eull,
    0xbecb5a0f5848bef1ull, 0xbecb5a0f5848bef1ull, 0xbea5bc5cda0ec1b8ull, 0xbea5bc5cda0ec1b8ull,
    0x3ec6cda0cc3ab398ull, 0x3ec6cda0cc3ab398ull, 0x3efc44e9e73997a0ull, 0x3efc44e9e73997a0ull,
    0xbfede7168e97071cull, 0x8ull, 0xbfcc5a3a5c1c7000ull, 0xc06de00000000000ull,
    0x7ull, NAN_BITS, NAN_BITS, 0x3fe401a15671e520ull,
    0xaull, 0x3fca15671e520000ull, 0x4084000000000000ull, 0x9ull,
    0x280ull, 0x280ull, 0xbfef1ccb98775978ull, 0x9ull,
    0xbfe99730eeb2f000ull, 0xc07f100000000000ull, 0x8ull, NAN_BITS,
    NAN_BITS, 0xbfe0426461517351ull, 0xaull, 0xbfd3230a8b9a8800ull,
    0xc080400000000000ull, 0x9ull, NAN_BITS, NAN_BITS,
    0x3fea446929f8aa5aull, 0xaull, 0x3fe1a4a7e2a96800ull, 0x408a400000000000ull,
    0x9ull, 0x349ull, 0x349ull, 0xbfe927022b44f726ull,
    0x9ull, 0xbfdc08ad13dc9800ull, 0xc079200000000000ull, 0x8ull,
    NAN_BITS, NAN_BITS,
};
static unsigned k, bad;

static int64_t key(uint64_t u, int bits) {
  uint64_t sign = 1ull << (bits - 1);
  return u & sign ? -(int64_t)(u & (sign - 1)) : (int64_t)(u & (sign - 1));
}

/* tol: the allowed difference in ULP; 0 also demands the same sign of zero */
static void chk(const char* name, int i, uint64_t got, int bits, int tol) {
#ifdef DUMP
  uint64_t em = bits == 64 ? 0x7ff0000000000000ull : 0x7f800000ull, fm = bits == 64 ? 0xfffffffffffffull : 0x7fffffull;
  (void)name; (void)i; (void)tol;
  printf("0x%llxull,\n", (got & em) == em && (got & fm) && bits != 0 && !strstr(name, "_e") ? NAN_BITS : (unsigned long long)got);
  return;
#else
  uint64_t want = E[k++];
  int64_t d;

  if (want == NAN_BITS) {
    uint64_t exp_mask = bits == 64 ? 0x7ff0000000000000ull : 0x7f800000ull, frac = bits == 64 ? 0xfffffffffffffull : 0x7fffffull;
    if ((got & exp_mask) == exp_mask && (got & frac))
      return;
    d = 1 << 30;
  } else {
    d = key(got, bits) - key(want, bits);
    if (d < 0)
      d = -d;
    if (want << 1 == 0 && got != want)
      d = 1 << 30;
  }
  if (d > tol) {
    printf("%s[%d]: got %016llx, macOS %016llx (%lld ULP)\n", name, i, (unsigned long long)got, (unsigned long long)want, (long long)d);
    bad++;
  }
#endif
}
static void cd(const char* name, int i, double v, int tol) {
  uint64_t u;
  if (v != v) u = 0x7ff8000000000000ull; else memcpy(&u, &v, 8);
  chk(name, i, u, 64, tol);
}
static void cf(const char* name, int i, float v, int tol) {
  uint32_t u;
  memcpy(&u, &v, 4);
  chk(name, i, u, 32, tol);
}
static void ci(const char* name, int i, long v) {
  chk(name, i, (uint64_t)v, 64, 0);
}

int main(void) {
  volatile double x, y;
  double (*volatile f)(double);
  double (*volatile g)(double, double);
  float (*volatile ff)(float);
  float (*volatile gf)(float, float);
  int i;
  f = acos;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1, 1);
    cd("acos", i, f(x), 4);
  }
  ff = acosf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1, 1);
    cf("acosf", i, ff((float)x), 4);
  }
  f = asin;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1, 1);
    cd("asin", i, f(x), 4);
  }
  ff = asinf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1, 1);
    cf("asinf", i, ff((float)x), 4);
  }
  f = atan;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cd("atan", i, f(x), 4);
  }
  ff = atanf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cf("atanf", i, ff((float)x), 4);
  }
  f = cos;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("cos", i, f(x), 4);
  }
  ff = cosf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cf("cosf", i, ff((float)x), 4);
  }
  f = sin;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("sin", i, f(x), 4);
  }
  ff = sinf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cf("sinf", i, ff((float)x), 4);
  }
  f = tan;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    cd("tan", i, f(x), 4);
  }
  ff = tanf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    cf("tanf", i, ff((float)x), 4);
  }
  f = acosh;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1, 50);
    cd("acosh", i, f(x), 4);
  }
  ff = acoshf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1, 50);
    cf("acoshf", i, ff((float)x), 4);
  }
  f = asinh;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cd("asinh", i, f(x), 4);
  }
  ff = asinhf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cf("asinhf", i, ff((float)x), 4);
  }
  f = atanh;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1, 1);
    cd("atanh", i, f(x), 4);
  }
  ff = atanhf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1, 1);
    cf("atanhf", i, ff((float)x), 4);
  }
  f = cosh;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-20, 20);
    cd("cosh", i, f(x), 4);
  }
  ff = coshf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-20, 20);
    cf("coshf", i, ff((float)x), 4);
  }
  f = sinh;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-20, 20);
    cd("sinh", i, f(x), 4);
  }
  ff = sinhf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-20, 20);
    cf("sinhf", i, ff((float)x), 4);
  }
  f = tanh;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-5, 5);
    cd("tanh", i, f(x), 4);
  }
  ff = tanhf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-5, 5);
    cf("tanhf", i, ff((float)x), 4);
  }
  f = exp;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cd("exp", i, f(x), 4);
  }
  ff = expf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cf("expf", i, ff((float)x), 4);
  }
  f = exp2;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cd("exp2", i, f(x), 4);
  }
  ff = exp2f;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-50, 50);
    cf("exp2f", i, ff((float)x), 4);
  }
  f = expm1;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-5, 5);
    cd("expm1", i, f(x), 4);
  }
  ff = expm1f;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-5, 5);
    cf("expm1f", i, ff((float)x), 4);
  }
  f = log;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cd("log", i, f(x), 4);
  }
  ff = logf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cf("logf", i, ff((float)x), 4);
  }
  f = log10;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cd("log10", i, f(x), 4);
  }
  ff = log10f;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cf("log10f", i, ff((float)x), 4);
  }
  f = log2;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cd("log2", i, f(x), 4);
  }
  ff = log2f;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cf("log2f", i, ff((float)x), 4);
  }
  f = log1p;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-0.9, 100);
    cd("log1p", i, f(x), 4);
  }
  ff = log1pf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-0.9, 100);
    cf("log1pf", i, ff((float)x), 4);
  }
  f = cbrt;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1000, 1000);
    cd("cbrt", i, f(x), 4);
  }
  ff = cbrtf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-1000, 1000);
    cf("cbrtf", i, ff((float)x), 4);
  }
  f = sqrt;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0, 1000);
    cd("sqrt", i, f(x), 0);
  }
  ff = sqrtf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0, 1000);
    cf("sqrtf", i, ff((float)x), 0);
  }
  f = erf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-4, 4);
    cd("erf", i, f(x), 4);
  }
  ff = erff;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-4, 4);
    cf("erff", i, ff((float)x), 4);
  }
  f = erfc;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-4, 6);
    cd("erfc", i, f(x), 4);
  }
  ff = erfcf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-4, 6);
    cf("erfcf", i, ff((float)x), 4);
  }
  f = lgamma;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0.1, 50);
    cd("lgamma", i, f(x), 16);
  }
  ff = lgammaf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0.1, 50);
    cf("lgammaf", i, ff((float)x), 16);
  }
  f = tgamma;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0.1, 20);
    cd("tgamma", i, f(x), 8);
  }
  ff = tgammaf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0.1, 20);
    cf("tgammaf", i, ff((float)x), 4);
  }
  f = logb;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(1e-05, 100000.0);
    cd("logb", i, f(x), 0);
  }
  f = ceil;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("ceil", i, f(x), 0);
  }
  f = floor;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("floor", i, f(x), 0);
  }
  f = round;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("round", i, f(x), 0);
  }
  f = trunc;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("trunc", i, f(x), 0);
  }
  f = rint;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("rint", i, f(x), 0);
  }
  f = nearbyint;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("nearbyint", i, f(x), 0);
  }
  f = fabs;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    cd("fabs", i, f(x), 0);
  }
  g = atan2;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("atan2", i, g(x, y), 4);
  }
  gf = atan2f;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cf("atan2f", i, gf((float)x, (float)y), 4);
  }
  g = pow;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0.01, 50);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("pow", i, g(x, y), 4);
  }
  gf = powf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(0.01, 50);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cf("powf", i, gf((float)x, (float)y), 4);
  }
  g = hypot;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-100, 100);
    cd("hypot", i, g(x, y), 4);
  }
  gf = hypotf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-100, 100);
    cf("hypotf", i, gf((float)x, (float)y), 4);
  }
  g = fmod;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(0.1, 10);
    cd("fmod", i, g(x, y), 0);
  }
  gf = fmodf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(0.1, 10);
    cf("fmodf", i, gf((float)x, (float)y), 0);
  }
  g = remainder;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(0.1, 10);
    cd("remainder", i, g(x, y), 0);
  }
  gf = remainderf;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-100, 100);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(0.1, 10);
    cf("remainderf", i, gf((float)x, (float)y), 0);
  }
  g = fdim;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("fdim", i, g(x, y), 0);
  }
  g = fmax;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("fmax", i, g(x, y), 0);
  }
  g = fmin;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("fmin", i, g(x, y), 0);
  }
  g = copysign;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("copysign", i, g(x, y), 0);
  }
  g = nextafter;
  for (i = 0; i < N + NSP; i++) {
    x = i < NSP ? sp[i] : rnd(-10, 10);
    y = i < NSP ? sp[(i * 7 + 3) % NSP] : rnd(-10, 10);
    cd("nextafter", i, g(x, y), 0);
  }
  for (i = 0; i < N; i++) {
    double a = rnd(-10, 10), b = rnd(-10, 10), c = rnd(-10, 10);
    volatile double va = a, vb = b, vc = c;
    cd("fma", i, fma(va, vb, vc), 0);
  }
  for (i = 0; i < N; i++) {
    volatile double a = rnd(-1000, 1000);
    volatile int e = (i % 60) - 30;
    cd("ldexp", i, ldexp(a, e), 0);
    cd("scalbn", i, scalbn(a, e), 0);
  }
  for (i = 0; i < N; i++) {
    volatile double a = rnd(-1000, 1000);
    int e;
    double ip, m = frexp(a, &e);
    cd("frexp", i, m, 0);
    ci("frexp_e", i, e);
    cd("modf", i, modf(a, &ip), 0);
    cd("modf_i", i, ip, 0);
    ci("ilogb", i, ilogb(a));
    ci("lround", i, lround(a));
    ci("lrint", i, lrint(a));
  }
  if (bad)
    return 1;
  puts("libm-macos ok");
  return 0;
}
