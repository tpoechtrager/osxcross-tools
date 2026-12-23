int link_opts_dyn(void) { return 4; }
static int hidden_in_list(void) { return 5; }
int other_exported(void) { return hidden_in_list(); }
