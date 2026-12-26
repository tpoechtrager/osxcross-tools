# Runs tests of OpenSSL and of the system libraries, each one as a target, so
# that make -j runs them at the same time. Run by probe-start.mk, which passes
# the command of the target <name> in PROBE_<name>. The tests of the system
# libraries keep their results; the one of OpenSSL is printed. Their messages go
# to stderr, which reaches the terminal. A command that fails does not stop the
# others; its caller runs it again.

PROBES = xz libdeflate bzip2 lzfse

.PHONY: openssl $(PROBES)
openssl:
	@eval "$$PROBE_$@" || :

$(PROBES):
	@eval "$$PROBE_$@" >/dev/null || :
