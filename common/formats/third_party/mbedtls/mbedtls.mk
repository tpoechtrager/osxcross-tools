# Builds the static library of our own Mbed TLS. Run by tls/tls-check.sh, not
# included by another makefile. CMake, the build system of Mbed TLS, is not
# used. See README.md.
#
#   MBEDTLS_SRC     the source
#   MBEDTLS_OBJ     where the objects and libmbedtls.a go
#   MBEDTLS_CC, AR  the C compiler with its flags (shell text), the archiver
#
# These come in the environment.

HERE := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
CRYPTO = tf-psa-crypto
BUILTIN = $(CRYPTO)/drivers/builtin

# What a client needs with mbedtls-config.h and crypto-config.h, on all
# processors and systems.
SRCS = \
  $(BUILTIN)/src/aes.c \
  $(BUILTIN)/src/aesce.c \
  $(BUILTIN)/src/aesni.c \
  $(BUILTIN)/src/bignum.c \
  $(BUILTIN)/src/bignum_core.c \
  $(BUILTIN)/src/bignum_mod.c \
  $(BUILTIN)/src/bignum_mod_raw.c \
  $(BUILTIN)/src/block_cipher.c \
  $(BUILTIN)/src/ccm.c \
  $(BUILTIN)/src/chacha20.c \
  $(BUILTIN)/src/chacha20_neon.c \
  $(BUILTIN)/src/chachapoly.c \
  $(BUILTIN)/src/cipher.c \
  $(BUILTIN)/src/cipher_wrap.c \
  $(BUILTIN)/src/ctr_drbg.c \
  $(BUILTIN)/src/ecdsa.c \
  $(BUILTIN)/src/ecp.c \
  $(BUILTIN)/src/ecp_curves.c \
  $(BUILTIN)/src/ecp_curves_new.c \
  $(BUILTIN)/src/entropy.c \
  $(BUILTIN)/src/entropy_poll.c \
  $(BUILTIN)/src/gcm.c \
  $(BUILTIN)/src/poly1305.c \
  $(BUILTIN)/src/psa_crypto_aead.c \
  $(BUILTIN)/src/psa_crypto_cipher.c \
  $(BUILTIN)/src/psa_crypto_ecp.c \
  $(BUILTIN)/src/psa_crypto_hash.c \
  $(BUILTIN)/src/psa_crypto_mac.c \
  $(BUILTIN)/src/psa_crypto_rsa.c \
  $(BUILTIN)/src/psa_util_internal.c \
  $(BUILTIN)/src/rsa.c \
  $(BUILTIN)/src/rsa_alt_helpers.c \
  $(BUILTIN)/src/sha1.c \
  $(BUILTIN)/src/sha256.c \
  $(BUILTIN)/src/sha512.c \
  $(CRYPTO)/core/psa_crypto.c \
  $(CRYPTO)/core/psa_crypto_client.c \
  $(CRYPTO)/core/psa_crypto_driver_wrappers_no_static.c \
  $(CRYPTO)/core/psa_crypto_random.c \
  $(CRYPTO)/core/psa_crypto_slot_management.c \
  $(CRYPTO)/core/psa_util.c \
  $(CRYPTO)/core/tf_psa_crypto_config.c \
  $(CRYPTO)/extras/md.c \
  $(CRYPTO)/extras/pk.c \
  $(CRYPTO)/extras/pk_ecc.c \
  $(CRYPTO)/extras/pk_rsa.c \
  $(CRYPTO)/extras/pk_wrap.c \
  $(CRYPTO)/extras/pkparse.c \
  $(CRYPTO)/platform/platform.c \
  $(CRYPTO)/platform/platform_util.c \
  $(CRYPTO)/utilities/asn1parse.c \
  $(CRYPTO)/utilities/asn1write.c \
  $(CRYPTO)/utilities/base64.c \
  $(CRYPTO)/utilities/constant_time.c \
  $(CRYPTO)/utilities/oid.c \
  $(CRYPTO)/utilities/pem.c \
  library/error.c \
  library/mbedtls_config.c \
  library/ssl_ciphersuites.c \
  library/ssl_client.c \
  library/ssl_msg.c \
  library/ssl_tls.c \
  library/ssl_tls12_client.c \
  library/ssl_tls13_client.c \
  library/ssl_tls13_generic.c \
  library/ssl_tls13_keys.c \
  library/version.c \
  library/x509.c \
  library/x509_crt.c \
  library/x509_oid.c

INCLUDES = include library \
  $(addprefix $(CRYPTO)/,include core platform utilities dispatch extras) \
  $(BUILTIN)/include $(BUILTIN)/src
OBJS = $(addprefix $(MBEDTLS_OBJ)/,$(SRCS:.c=.o))

MAKEFLAGS += -r
$(MBEDTLS_OBJ)/libmbedtls.a: $(OBJS)
	@rm -f $@ && $(AR) rcs $@.tmp $(OBJS) && mv $@.tmp $@

# -w: the code is not ours. -x c: the compiler may be one for C++.
$(MBEDTLS_OBJ)/%.o: $(MBEDTLS_SRC)/%.c
	@mkdir -p $(@D)
	@echo "$$MBEDTLS_CC $<"
	@eval "$$MBEDTLS_CC -std=c99 -w -MD -MP $(addprefix -I'$(MBEDTLS_SRC)'/,$(INCLUDES)) \
	  -DMBEDTLS_CONFIG_FILE='\"$(HERE)/mbedtls-config.h\"' \
	  -DTF_PSA_CRYPTO_CONFIG_FILE='\"$(HERE)/crypto-config.h\"' \
	  -c -o '$@' -x c '$<'"

-include $(OBJS:.o=.d)
