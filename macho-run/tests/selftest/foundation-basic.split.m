//--- foundation-basic.m
// Foundation of OPTLIBS=foundation: strings, collections, numbers, data, literals, fast enumeration, blocks,
// weak references and NSException. The program prints values, not -description of containers, whose quoting differs
// between Darling and macOS.
#import <Foundation/Foundation.h>
@protocol Frob - (void)frobnicate; @end
@interface Item : NSObject
@property (copy) NSString *name;
@property int weight;
@end
@implementation Item
- (NSString *)description { return [NSString stringWithFormat:@"<%@:%d>", self.name, self.weight]; }
@end
#define P(...) printf("%s\n", [[NSString stringWithFormat:__VA_ARGS__] UTF8String])
int main(void){ setvbuf(stdout,0,_IONBF,0); @autoreleasepool {
  NSArray *a = @[@"pear", @"apple", @"fig"]; P(@"%lu %@", a.count, a[1]);
  P(@"%@", [[a sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@" "]);
  P(@"%@", [a componentsJoinedByString:@","]);
  NSDictionary *d = @{@"b": @2, @"a": @1, @"pi": @3.5, @"yes": @YES};
  P(@"%lu", d.count); P(@"%@ %d %f %d", d[@"a"], [d[@"b"] intValue], [d[@"pi"] doubleValue], [d[@"yes"] boolValue]);
  NSNumber *n = @42; P(@"%@ %d %@ %s", n, [n isEqual:@42], n.stringValue, n.objCType);
  P(@"%d %d %d", [@7 compare:@9] == NSOrderedAscending, [@"abc" isEqualToString:@"abc"], [@[@1] isEqual:@[@1]]);
  NSMutableArray *m = [NSMutableArray array]; for (int i=0;i<10;i++) [m addObject:@(i*i)];
  long sum=0; for (NSNumber *x in m) sum += x.longValue; P(@"sum %ld last %@", sum, m.lastObject);
  NSMutableDictionary *md = [NSMutableDictionary dictionary]; md[@"k"]=@"v"; md[@"j"]=@"w"; [md removeObjectForKey:@"k"]; P(@"%lu %@ %@", md.count, md[@"j"], md[@"k"]);
  NSSet *set = [NSSet setWithArray:@[@1,@2,@2,@3]]; P(@"%lu %d", set.count, [set containsObject:@2]);
  NSMutableSet *ms=[NSMutableSet setWithSet:set]; [ms removeObject:@1]; P(@"%lu", ms.count);
  NSData *data = [@"data!" dataUsingEncoding:NSUTF8StringEncoding]; P(@"%lu %d", data.length, ((const char *)data.bytes)[0]);
  P(@"%@", [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]);
  NSMutableString *str=[NSMutableString stringWithString:@"a-b-c"]; [str appendFormat:@"-%d", 4]; P(@"%@ %@", str, [[str componentsSeparatedByString:@"-"] componentsJoinedByString:@"+"]);
  P(@"%@ %lu %C", [str substringWithRange:NSMakeRange(2,3)], [str rangeOfString:@"b"].location, [str characterAtIndex:0]);
  Item *it=[Item new]; it.name=@"box"; it.weight=3; P(@"%@", it);
  P(@"%@ %@", NSStringFromClass([it class]), [NSString class]);
  P(@"%@ %@", [it valueForKey:@"name"], [[@[it] valueForKey:@"weight"] firstObject]);
  [a enumerateObjectsUsingBlock:^(id o, NSUInteger i, BOOL *stop){ P(@"%lu=%@", i, o); if(i==1)*stop=YES; }];
  __weak Item *w; @autoreleasepool { Item *t=[Item new]; w=t; } P(@"weak %@", w);
  @try { [a objectAtIndex:9]; } @catch (NSException *e) { P(@"%@", e.name); } @finally { P(@"finally"); }
  @try { [NSException raise:@"MyError" format:@"code %d", 7]; } @catch (NSException *e) { P(@"%@ %@ %@", e.name, e.reason, e); }
  @try { [(id<Frob>)it frobnicate]; } @catch (NSException *e) { P(@"%@: %d", e.name, [e.reason hasPrefix:@"-[Item frobnicate]: unrecognized selector sent to instance "]); }
  @try { for (id x in m) [m addObject:x]; } @catch (NSException *e) { P(@"%@", e.name); }
  NSError *err=[NSError errorWithDomain:@"d" code:3 userInfo:nil]; P(@"%@ %ld", err.domain, (long)err.code);
  P(@"%@", [NSNull null]);
  P(@"%d %@", [@"Straße" length] == 6, [@"ÄÖ abc" lowercaseString]);
  P(@"%.2f %5.1f|%-4@|", 3.14159, 2.0, @"x");
  NSLog(@"done %@ %d", @"with NSLog", 5);
} return 0; }
//--- foundation-basic.expected
3 apple
apple fig pear
pear,apple,fig
4
1 2 3.500000 1
42 1 42 i
1 1 1
sum 285 last 81
1 w (null)
3 1
2
5 100
data!
a-b-c-4 a+b+c+4
b-c 2 a
<box:3>
Item NSString
box 3
0=pear
1=apple
weak (null)
NSRangeException
finally
MyError code 7 code 7
NSInvalidArgumentException: 1
NSGenericException
d 3
<null>
1 äö abc
3.14   2.0|x|
