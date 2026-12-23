#import <Foundation/Foundation.h>
#include <vector>

extern "C" void asm_s(void);
extern "C" void asm_S(void);

int main(int argc, const char **argv) {
    std::vector<int> v{argc};
    @autoreleasepool { NSLog(@"%zu", v.size()); }
    (void)argv;
    return 0;
}
