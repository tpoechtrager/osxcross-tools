// No include guard, as in projects that rely on #import: the header must
// be the same file wherever it is found from.
struct KitCore {
    int value;
};

int kitCoreValue(const struct KitCore *core);
