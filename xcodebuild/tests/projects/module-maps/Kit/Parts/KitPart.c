// KitCore.h in another directory is found through the header maps; Kit.h
// then imports the copy of KitPart.h in the product, which must not
// define struct KitPart a second time.
#import "KitCore.h"
#import "KitPart.h"
#import <Kit/Kit.h>

int kitPartValue(const struct KitPart *part) {
    return kitCoreValue(&part->core);
}
