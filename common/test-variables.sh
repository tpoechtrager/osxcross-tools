# shellcheck shell=bash
# The variables of the libraries of common/ that the build of a test reads. A
# run.sh sources this file (it is not run), calls a function for each kind of
# library that it uses and then sources ../test-framework/run-tests.sh.

# addVariables <names> <lines of --help>
addVariables() {
  buildVariables="${buildVariables:-} $1"
  buildHelp="${buildHelp:+$buildHelp
}$2"
}

useCC() {
  addVariables CC \
'  CC                                the C compiler'
}

# The libraries that common/formats builds or finds.
useFormats() {
  addVariables "XZ_SOURCE LIBDEFLATE_SOURCE BZIP2_SOURCE LZFSE LZFSE_SOURCE
                SYSTEM_LZMA SYSTEM_LIBDEFLATE SYSTEM_BZIP2 SYSTEM_LZFSE" \
'  XZ_SOURCE, LIBDEFLATE_SOURCE, BZIP2_SOURCE, LZFSE, LZFSE_SOURCE,
  SYSTEM_LZMA, SYSTEM_LIBDEFLATE, SYSTEM_BZIP2, SYSTEM_LZFSE
                                    for liblzma, libdeflate, libbz2 and
                                    (LZFSE=1) the LZFSE library
                                    (see common/docs/building.md)'
}

useCrypto() {
  addVariables "ENABLE_OPENSSL OPENSSL_CFLAGS OPENSSL_LIBS BUILTIN CRYPTO" \
'  ENABLE_OPENSSL, OPENSSL_CFLAGS,   the crypto backends (see
  OPENSSL_LIBS, BUILTIN, CRYPTO     common/crypto/crypto.mk)'
}

useTLS() {
  addVariables "ENABLE_MBEDTLS SYSTEM_MBEDTLS SYSTEM_MBEDTLS_CFLAGS
                SYSTEM_MBEDTLS_LIBS MBEDTLS_SOURCE" \
'  ENABLE_MBEDTLS, SYSTEM_MBEDTLS,   the TLS backends (see
  SYSTEM_MBEDTLS_CFLAGS,            common/tls/tls.mk)
  SYSTEM_MBEDTLS_LIBS, MBEDTLS_SOURCE'
}
