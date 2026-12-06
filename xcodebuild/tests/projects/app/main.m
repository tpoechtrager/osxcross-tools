#import <Cocoa/Cocoa.h>
#import "AppDelegate.h"

int main(int argc, const char **argv) {
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        AppDelegate *d = [[AppDelegate alloc] init];
        app.delegate = d;
        return 0;
    }
}
