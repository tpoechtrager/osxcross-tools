# Compiles the objects of the test of an external library, run by
# openssl-probe.sh and tls-check.sh, which have the variables. Only the sources
# that changed, or whose headers did, are compiled again.
#
#   CS_ROOT, CS_DIR      the root of the repository, where the objects go
#   CS_OBJS              the objects, relative to common/
#   CS_CXX, CS_FLAGS     the command of the objects of the library
#   CS_LIBRARY_OBJS      those of the objects that see the external library
#   CS_CFLAGS            the flags for it, after the others
#
# The backend among them is the object that our library gets, so it is compiled
# as the library compiles its sources. No other source sees the headers of the
# external library.

MAKEFLAGS += -r
OBJS := $(addprefix $(CS_DIR)/,$(CS_OBJS))

.PHONY: all
all: $(OBJS)

$(addprefix $(CS_DIR)/,$(CS_LIBRARY_OBJS)): export CS_OBJECT_FLAGS = $(CS_CFLAGS)

# The compiler and the flags are shell text, as in the recipes of the build. An
# object gets its name when it is complete: another build may read it.
$(CS_DIR)/%.o: $(CS_ROOT)/common/%.cpp
	@mkdir -p $(@D)
	@echo "$$CS_CXX $$CS_FLAGS $$CS_OBJECT_FLAGS -c $<"
	@eval "$$CS_CXX $$CS_FLAGS $$CS_OBJECT_FLAGS -MF '$(@:.o=.d)' -MT '$@' \
	  -c -o '$@.tmp' '$<'"
	@mv '$@.tmp' '$@'

-include $(OBJS:.o=.d)
