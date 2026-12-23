// CoreServices.framework: programs name it in their link without using a symbol of it (curl for macOS), so the
// library itself is empty.
__attribute__((visibility("default"))) int emu_coreservices_stand_in;
