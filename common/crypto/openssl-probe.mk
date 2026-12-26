# Compiles the objects of the test of OpenSSL, run by openssl-probe.sh, which
# has the variables. Only the sources that changed, or whose headers did, are
# compiled again.
#
# openssl.o is the object that the library gets, so it is compiled as the
# library compiles its sources, with CS_CFLAGS after the other flags. No other
# source sees the headers of OpenSSL.

MAKEFLAGS += -r
OBJS := $(addprefix $(CS_DIR)/,$(CS_OBJS))

.PHONY: all
all: $(OBJS)

$(CS_DIR)/crypto/openssl/openssl.o: export CS_OBJECT_FLAGS = $(CS_CFLAGS)

# The compiler and the flags are shell text, as in the recipes of the build. An
# object gets its name when it is complete: another build may read it.
$(CS_DIR)/%.o: $(CS_ROOT)/common/%.cpp
	@mkdir -p $(@D)
	@echo "$$CS_CXX $$CS_FLAGS $$CS_OBJECT_FLAGS -c $<"
	@eval "$$CS_CXX $$CS_FLAGS $$CS_OBJECT_FLAGS -MF '$(@:.o=.d)' -MT '$@' \
	  -c -o '$@.tmp' '$<'"
	@mv '$@.tmp' '$@'

-include $(OBJS:.o=.d)
