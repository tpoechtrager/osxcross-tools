/* libreex.dylib re-exports dep_value of libreexdep.dylib with -reexported_symbols_list: its export trie has a
   re-export entry (EXPORT_SYMBOL_FLAGS_REEXPORT) instead of an address. */
int reexport_own(void) { return 3; }
