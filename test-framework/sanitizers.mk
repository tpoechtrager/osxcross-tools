# The sanitizers of the tests. Include this after HOST_OS, CXX and OBJ are set.
#
# If SANITIZE is not set, it is address,undefined if a program that is built
# with them runs, else empty (empty on OpenBSD). A SANITIZE of the user that
# does not work is an error. The result is kept in $(OBJ)/.sanitizers until
# the compiler changes.
#
# $(SANITIZER_WARNING) is a recipe line for the end of the build.

SANITIZER_WARNING =

# Not for goals that build nothing.
ifneq ($(filter-out clean print-variants,$(or $(MAKECMDGOALS),all)),)

ifeq ($(origin SANITIZE),undefined)
ifeq ($(HOST_OS),OpenBSD)
SANITIZE :=
SANITIZE_WANTED :=
else
SANITIZE_WANTED := address,undefined
endif
else
SANITIZE_WANTED := $(strip $(SANITIZE))
endif

ifneq ($(SANITIZE_WANTED),)
# The program of the check stays in $(OBJ) as .sanitizers-probe.
SANITIZE_WORKS := $(shell \
  mkdir -p '$(OBJ)'; \
  file='$(OBJ)/.sanitizers'; \
  probe='$(OBJ)/.sanitizers-probe'; \
  key="$(SANITIZE_WANTED) $(CXX) $$(LC_ALL=C $(CXX) --version 2>&1)"; \
  old=$$(cat "$$file" 2>/dev/null); \
  if [ "$$old" = "yes $$key" ]; then echo yes; \
  elif [ "$$old" = "no $$key" ]; then echo no; \
  else \
    result=no; \
    echo 'int main() { return 0; }' > "$$probe.cpp"; \
    $(CXX) -fsanitize=$(SANITIZE_WANTED) -o "$$probe" "$$probe.cpp" \
      $(LDFLAGS) >/dev/null 2>&1 && { "$$probe"; } >/dev/null 2>&1 && \
      result=yes; \
    printf '%s %s\n' "$$result" "$$key" > "$$file"; \
    echo "$$result"; \
  fi)

ifeq ($(SANITIZE_WORKS),yes)
SANITIZE := $(SANITIZE_WANTED)
else ifeq ($(origin SANITIZE),undefined)
SANITIZE :=
SANITIZER_WARNING = @printf '%s\n' '' \
  'WARNING: built without sanitizers. Memory errors and undefined behavior' \
  'are NOT detected in this run: the sanitizer runtime of the compiler is' \
  'missing or does not work ($(CXX)).' \
  'After installing it, delete $(OBJ)/.sanitizers.' >&2
else
$(error SANITIZE=$(SANITIZE): $(CXX) cannot build and run a program with -fsanitize=$(SANITIZE))
endif
endif

endif
