/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

// NSURLRequest, NSURLResponse and the synchronous loading of NSURLConnection, for http and https with the libcurl of the
// runtime. Darling takes them from CFNetwork, which there is not. There is no loading with a delegate or a block, no
// cache, no cookies and no authentication.
#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

#if __has_include(<curl/curl.h>)
#define CURL_DISABLE_TYPECHECK
#include <curl/curl.h>
#define HAVE_CURL 1
#endif

// The name in FIELDS that is NAME apart from the case, or nil.
static NSString* field_name(NSDictionary* fields, NSString* name) {
  for (NSString* key in fields)
    if ([key caseInsensitiveCompare:name] == NSOrderedSame)
      return key;

  return nil;
}

@interface NSURLRequestInternal : NSObject {
 @public
  NSURL* url;
  NSString* method;
  NSData* body;
  NSMutableDictionary* fields;
  NSTimeInterval timeout;
  NSURLRequestCachePolicy policy;
}
@end

@implementation NSURLRequestInternal
- (void)dealloc {
  [url release];
  [method release];
  [body release];
  [fields release];
  [super dealloc];
}
@end

// The spelling that macOS gives these fields of a response; other names keep that of the server.
static NSString* canonical_name(NSString* name) {
  static NSString* const standard[] = {
      @"Accept",           @"Accept-Encoding",     @"Accept-Language",     @"Accept-Ranges",
      @"Access-Control-Allow-Origin",              @"Age",                 @"Alt-Svc",
      @"Authentication-Info",                      @"Authorization",       @"Cache-Control",
      @"Connection",       @"Content-Disposition", @"Content-Encoding",    @"Content-Language",
      @"Content-Length",   @"Content-Location",    @"Content-Type",        @"Cookie",
      @"Date",             @"Etag",                @"Expect",              @"Expires",
      @"Host",             @"If-Modified-Since",   @"If-None-Match",       @"If-Range",
      @"Keep-Alive",       @"Last-Modified",       @"Link",                @"Location",
      @"Pragma",           @"Proxy-Authenticate",  @"Proxy-Authorization", @"Proxy-Connection",
      @"Range",            @"Referer",             @"Server",              @"Set-Cookie",
      @"Set-Cookie2",      @"Transfer-Encoding",   @"Upgrade",             @"User-Agent",
      @"Vary",             @"Via",                 @"Www-Authenticate",
  };

  for (size_t i = 0; i < sizeof standard / sizeof *standard; i++)
    if ([name caseInsensitiveCompare:standard[i]] == NSOrderedSame)
      return standard[i];

  return name;
}

static Boolean same_name(const void* a, const void* b) {
  return CFStringCompare(a, b, kCFCompareCaseInsensitive) == kCFCompareEqualTo;
}

static CFHashCode name_hash(const void* name) {
  return [[(NSString*)name lowercaseString] hash];
}

// The header fields of a response, which are found in any case, also in a copy.
static NSDictionary* response_fields(NSDictionary* fields) {
  CFDictionaryKeyCallBacks keys = kCFTypeDictionaryKeyCallBacks;

  keys.equal = same_name;
  keys.hash = name_hash;

  CFMutableDictionaryRef result = CFDictionaryCreateMutable(NULL, 0, &keys, &kCFTypeDictionaryValueCallBacks);

  for (NSString* name in fields)
    CFDictionarySetValue(result, canonical_name(name), fields[name]);

  return [(NSDictionary*)result autorelease];
}

// The header fields of an archive: strings to strings.
static NSDictionary* decode_fields(NSCoder* coder) {
  NSSet* types = [NSSet setWithObjects:[NSDictionary class], [NSString class], nil];

  return [coder decodeObjectOfClasses:types forKey:@"fields"];
}

EXPORT
@implementation NSURLRequest

+ (BOOL)supportsSecureCoding {
  return YES;
}

+ (id)requestWithURL:(NSURL*)URL {
  return [[[self alloc] initWithURL:URL] autorelease];
}

+ (id)requestWithURL:(NSURL*)URL cachePolicy:(NSURLRequestCachePolicy)cachePolicy timeoutInterval:(NSTimeInterval)seconds {
  return [[[self alloc] initWithURL:URL cachePolicy:cachePolicy timeoutInterval:seconds] autorelease];
}

- (id)initWithURL:(NSURL*)URL {
  return [self initWithURL:URL cachePolicy:NSURLRequestUseProtocolCachePolicy timeoutInterval:60];
}

- (id)initWithURL:(NSURL*)URL cachePolicy:(NSURLRequestCachePolicy)cachePolicy timeoutInterval:(NSTimeInterval)seconds {
  if ((self = [super init])) {
    _internal = [NSURLRequestInternal new];
    _internal->url = [URL copy];
    _internal->method = @"GET";
    _internal->fields = [NSMutableDictionary new];
    _internal->timeout = seconds;
    _internal->policy = cachePolicy;
  }

  return self;
}

- (id)init {
  return [self initWithURL:nil];
}

- (void)dealloc {
  [_internal release];
  [super dealloc];
}

// The keys are those of this implementation: an archive of macOS does not load.
- (void)encodeWithCoder:(NSCoder*)coder {
  [coder encodeObject:_internal->url forKey:@"URL"];
  [coder encodeObject:_internal->method forKey:@"method"];
  [coder encodeObject:_internal->body forKey:@"body"];
  [coder encodeObject:_internal->fields forKey:@"fields"];
  [coder encodeDouble:_internal->timeout forKey:@"timeout"];
  [coder encodeInteger:_internal->policy forKey:@"cachePolicy"];
}

- (id)initWithCoder:(NSCoder*)coder {
  self = [self initWithURL:[coder decodeObjectOfClass:[NSURL class] forKey:@"URL"]
               cachePolicy:[coder decodeIntegerForKey:@"cachePolicy"]
           timeoutInterval:[coder decodeDoubleForKey:@"timeout"]];

  if (self) {
    NSString* method = [coder decodeObjectOfClass:[NSString class] forKey:@"method"];
    if (method)
      _internal->method = [method copy];
    _internal->body = [[coder decodeObjectOfClass:[NSData class] forKey:@"body"] copy];
    [_internal->fields addEntriesFromDictionary:decode_fields(coder)];
  }

  return self;
}

- (id)copyOfClass:(Class)type {
  NSURLRequest* copy = [[type alloc] initWithURL:_internal->url
                                     cachePolicy:_internal->policy
                                 timeoutInterval:_internal->timeout];

  copy->_internal->method = [_internal->method copy];
  copy->_internal->body = [_internal->body copy];
  [copy->_internal->fields addEntriesFromDictionary:_internal->fields];
  return copy;
}

- (id)copyWithZone:(NSZone*)zone {
  return [self copyOfClass:[NSURLRequest class]];
}

- (id)mutableCopyWithZone:(NSZone*)zone {
  return [self copyOfClass:[NSMutableURLRequest class]];
}

- (NSURL*)URL {
  return _internal->url;
}

- (NSURLRequestCachePolicy)cachePolicy {
  return _internal->policy;
}

- (NSTimeInterval)timeoutInterval {
  return _internal->timeout;
}

- (NSString*)HTTPMethod {
  return _internal->method;
}

- (NSData*)HTTPBody {
  return _internal->body;
}

- (NSDictionary*)allHTTPHeaderFields {
  return _internal->fields.count ? [NSDictionary dictionaryWithDictionary:_internal->fields] : nil;
}

- (NSString*)valueForHTTPHeaderField:(NSString*)field {
  NSString* name = field_name(_internal->fields, field);

  return name ? _internal->fields[name] : nil;
}

@end

EXPORT
@implementation NSMutableURLRequest

- (id)copyWithZone:(NSZone*)zone {
  return [self copyOfClass:[NSURLRequest class]];
}

- (void)setURL:(NSURL*)URL {
  [_internal->url autorelease];
  _internal->url = [URL copy];
}

- (void)setCachePolicy:(NSURLRequestCachePolicy)policy {
  _internal->policy = policy;
}

- (void)setTimeoutInterval:(NSTimeInterval)seconds {
  _internal->timeout = seconds;
}

// The standard methods that NSURLConnection of macOS writes in capitals. PATCH and TRACE are not among them.
- (void)setHTTPMethod:(NSString*)method {
  static NSString* const capitals[] = {@"GET", @"HEAD", @"POST", @"PUT", @"DELETE", @"OPTIONS", @"CONNECT"};

  for (size_t i = 0; i < sizeof capitals / sizeof *capitals; i++)
    if (method && [method caseInsensitiveCompare:capitals[i]] == NSOrderedSame)
      method = capitals[i];

  [_internal->method autorelease];
  _internal->method = [method copy];
}

- (void)setHTTPBody:(NSData*)data {
  [_internal->body autorelease];
  _internal->body = [data copy];
}

- (void)setValue:(NSString*)value forHTTPHeaderField:(NSString*)field {
  NSString* name = field_name(_internal->fields, field);

  // As on macOS, a value with a line break changes nothing, and a mutable string is not copied.
  if (value && [value rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"\r\n"]].length)
    return;

  if (name && !value)
    [_internal->fields removeObjectForKey:name];
  else if (value)
    _internal->fields[name ? name : field] = value;
}

- (void)addValue:(NSString*)value forHTTPHeaderField:(NSString*)field {
  NSString* old = [self valueForHTTPHeaderField:field];

  [self setValue:old ? [NSString stringWithFormat:@"%@,%@", old, value] : value forHTTPHeaderField:field];
}

// NSURLRequest.h says that this replaces the fields. macOS adds to them, also when FIELDS is empty or nil.
- (void)setAllHTTPHeaderFields:(NSDictionary*)fields {
  // FIELDS can be the dictionary that is changed here.
  NSDictionary* new = [[fields copy] autorelease];

  for (NSString* field in new)
    [self setValue:new[field] forHTTPHeaderField:field];
}

@end

@interface NSURLResponseInternal : NSObject {
 @public
  NSURL* url;
  NSString* type;
  NSString* encoding;
  long long length;
}
@end

@implementation NSURLResponseInternal
- (void)dealloc {
  [url release];
  [type release];
  [encoding release];
  [super dealloc];
}
@end

EXPORT
@implementation NSURLResponse

+ (BOOL)supportsSecureCoding {
  return YES;
}

- (instancetype)initWithURL:(NSURL*)URL
                   MIMEType:(NSString*)MIMEType
      expectedContentLength:(NSInteger)length
           textEncodingName:(NSString*)name {
  if ((self = [super init])) {
    _internal = [NSURLResponseInternal new];
    _internal->url = [URL copy];
    _internal->type = [MIMEType copy];
    _internal->encoding = [name copy];
    _internal->length = length;
  }

  return self;
}

- (void)dealloc {
  [_internal release];
  [super dealloc];
}

- (void)encodeWithCoder:(NSCoder*)coder {
  [coder encodeObject:_internal->url forKey:@"URL"];
  [coder encodeObject:_internal->type forKey:@"MIMEType"];
  [coder encodeObject:_internal->encoding forKey:@"textEncodingName"];
  [coder encodeInt64:_internal->length forKey:@"expectedContentLength"];
}

- (id)initWithCoder:(NSCoder*)coder {
  return [self initWithURL:[coder decodeObjectOfClass:[NSURL class] forKey:@"URL"]
                  MIMEType:[coder decodeObjectOfClass:[NSString class] forKey:@"MIMEType"]
     expectedContentLength:[coder decodeInt64ForKey:@"expectedContentLength"]
          textEncodingName:[coder decodeObjectOfClass:[NSString class] forKey:@"textEncodingName"]];
}

// A response does not change.
- (id)copyWithZone:(NSZone*)zone {
  return [self retain];
}

- (NSURL*)URL {
  return _internal->url;
}

- (NSString*)MIMEType {
  return _internal->type;
}

- (long long)expectedContentLength {
  return _internal->length;
}

- (NSString*)textEncodingName {
  return _internal->encoding;
}

@end

@interface NSHTTPURLResponseInternal : NSObject {
 @public
  NSInteger status;
  NSDictionary* fields;
}
@end

@implementation NSHTTPURLResponseInternal
- (void)dealloc {
  [fields release];
  [super dealloc];
}
@end

EXPORT
@implementation NSHTTPURLResponse

+ (BOOL)supportsSecureCoding {
  return YES;
}

- (instancetype)initWithURL:(NSURL*)URL
                 statusCode:(NSInteger)statusCode
                HTTPVersion:(NSString*)version
               headerFields:(NSDictionary*)fields {
  NSString* name = field_name(fields, @"Content-Type");
  NSString* type = nil;
  NSString* encoding = nil;

  for (NSString* part in [(name ? fields[name] : nil) componentsSeparatedByString:@";"]) {
    NSString* value = [[part stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]] lowercaseString];

    if (!type)
      type = value;
    else if ([value hasPrefix:@"charset="])
      encoding = [[value substringFromIndex:8] stringByReplacingOccurrencesOfString:@"\"" withString:@""];
  }

  name = field_name(fields, @"Content-Length");

  if ((self = [super initWithURL:URL
                        MIMEType:type
           expectedContentLength:name ? [fields[name] longLongValue] : NSURLResponseUnknownLength
                textEncodingName:encoding])) {
    _httpInternal = [NSHTTPURLResponseInternal new];
    _httpInternal->status = statusCode;
    _httpInternal->fields = [response_fields(fields) retain];
  }

  return self;
}

- (void)dealloc {
  [_httpInternal release];
  [super dealloc];
}

- (void)encodeWithCoder:(NSCoder*)coder {
  [super encodeWithCoder:coder];
  [coder encodeInteger:_httpInternal->status forKey:@"statusCode"];
  [coder encodeObject:_httpInternal->fields forKey:@"fields"];
}

- (id)initWithCoder:(NSCoder*)coder {
  if ((self = [super initWithCoder:coder])) {
    _httpInternal = [NSHTTPURLResponseInternal new];
    _httpInternal->status = [coder decodeIntegerForKey:@"statusCode"];
    _httpInternal->fields = [response_fields(decode_fields(coder)) retain];
  }

  return self;
}

- (NSInteger)statusCode {
  return _httpInternal->status;
}

- (NSDictionary*)allHeaderFields {
  return _httpInternal->fields;
}

- (NSString*)valueForHTTPHeaderField:(NSString*)field {
  NSString* name = field_name(_httpInternal->fields, field);

  return name ? _httpInternal->fields[name] : nil;
}

@end

static NSError* load_error(NSInteger code, NSURL* url, const char* description) {
  NSMutableDictionary* info = [NSMutableDictionary dictionary];

  info[NSLocalizedDescriptionKey] = @(description);
  if (url) {
    info[NSURLErrorFailingURLErrorKey] = url;
    info[NSURLErrorFailingURLStringErrorKey] = url.absoluteString;
  }

  return [NSError errorWithDomain:NSURLErrorDomain code:code userInfo:info];
}

#ifdef HAVE_CURL
struct curl {
  __typeof__(curl_global_init)* global_init;
  __typeof__(curl_easy_init)* init;
  __typeof__(curl_easy_setopt)* setopt;
  __typeof__(curl_easy_getinfo)* getinfo;
  __typeof__(curl_easy_strerror)* strerror;
  __typeof__(curl_easy_cleanup)* cleanup;
  __typeof__(curl_multi_init)* multi_init;
  __typeof__(curl_multi_add_handle)* multi_add;
  __typeof__(curl_multi_perform)* multi_perform;
  __typeof__(curl_multi_poll)* multi_poll;
  __typeof__(curl_multi_info_read)* multi_info;
  __typeof__(curl_multi_remove_handle)* multi_remove;
  __typeof__(curl_multi_cleanup)* multi_cleanup;
  __typeof__(curl_slist_append)* append;
  __typeof__(curl_slist_free_all)* free_list;
};

enum { MAX_REDIRECTS = 20 };

// The functions of libcurl, loaded on the first request, or NULL in a runtime without it.
static const struct curl* load_curl(void) {
  static struct curl curl;
  static BOOL loaded;
  static dispatch_once_t once;

  dispatch_once(&once, ^{
    void* library = dlopen("/usr/lib/libcurl.4.dylib", RTLD_NOW | RTLD_LOCAL);

    if (!library)
      return;

    curl.global_init = dlsym(library, "curl_global_init");
    curl.init = dlsym(library, "curl_easy_init");
    curl.setopt = dlsym(library, "curl_easy_setopt");
    curl.getinfo = dlsym(library, "curl_easy_getinfo");
    curl.strerror = dlsym(library, "curl_easy_strerror");
    curl.cleanup = dlsym(library, "curl_easy_cleanup");
    curl.multi_init = dlsym(library, "curl_multi_init");
    curl.multi_add = dlsym(library, "curl_multi_add_handle");
    curl.multi_perform = dlsym(library, "curl_multi_perform");
    curl.multi_poll = dlsym(library, "curl_multi_poll");
    curl.multi_info = dlsym(library, "curl_multi_info_read");
    curl.multi_remove = dlsym(library, "curl_multi_remove_handle");
    curl.multi_cleanup = dlsym(library, "curl_multi_cleanup");
    curl.append = dlsym(library, "curl_slist_append");
    curl.free_list = dlsym(library, "curl_slist_free_all");
    loaded = curl.global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
  });
  return loaded ? &curl : NULL;
}

// Whether TEXT is a token of HTTP (RFC 9110), as a method has to be.
static BOOL is_token(NSString* text) {
  for (NSUInteger i = 0; i < text.length; i++) {
    unichar c = [text characterAtIndex:i];

    if (c <= ' ' || c >= 127 || strchr("\"(),/:;<=>?@[\\]{}", c))
      return NO;
  }

  return text.length > 0;
}

// Whether TEXT can be in a line of the header: no line break, which would start another field, and no NUL, which
// would cut it off.
static BOOL is_field_value(NSString* text) {
  for (NSUInteger i = 0; i < text.length; i++) {
    unichar c = [text characterAtIndex:i];

    if (c == '\r' || c == '\n' || c == 0)
      return NO;
  }

  return YES;
}

// The request that follows REQUEST after the answer STATUS with the location TARGET, or nil when STATUS is not a
// redirect. As on macOS, a 303, and a 301 or 302 to a POST, ask for the location with GET and without the body, and
// no redirect takes the authorization along, also not to the same server. Cookie and Host fields do go to another one.
static NSURLRequest* redirected(NSURLRequest* request, NSInteger status, NSURL* target) {
  if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308)
    return nil;

  NSMutableURLRequest* next = [[request mutableCopy] autorelease];

  next.URL = target;

  if (status == 303 || ((status == 301 || status == 302) && [request.HTTPMethod isEqualToString:@"POST"])) {
    next.HTTPMethod = @"GET";
    next.HTTPBody = nil;
    [next setValue:nil forHTTPHeaderField:@"Content-Type"];
  }

  [next setValue:nil forHTTPHeaderField:@"Authorization"];
  [next setValue:nil forHTTPHeaderField:@"Proxy-Authorization"];
  return next;
}

// One response. The body is not collected in an NSMutableData, which ends the program when it cannot grow.
struct transfer {
  char* bytes;
  size_t length, capacity;
  BOOL full; // there was no memory for the body
  NSMutableDictionary* fields;
  uint64_t received; // bytes of header and body, to tell idle time
};

static size_t take_body(char* bytes, size_t size, size_t count, void* context) {
  struct transfer* transfer = context;
  size_t n = size * count;

  if (n > transfer->capacity - transfer->length) {
    size_t capacity = transfer->capacity ? transfer->capacity : 65536;

    while (capacity - transfer->length < n && capacity <= SIZE_MAX / 2)
      capacity *= 2;

    char* grown = capacity - transfer->length >= n ? realloc(transfer->bytes, capacity) : NULL;

    if (!grown) {
      transfer->full = YES;
      return 0;
    }

    transfer->bytes = grown;
    transfer->capacity = capacity;
  }

  memcpy(transfer->bytes + transfer->length, bytes, n);
  transfer->length += n;
  transfer->received += n;
  return n;
}

// One line of the header. A status line starts the header of the next response, after "100 Continue" for example.
static size_t take_header(char* bytes, size_t size, size_t count, void* context) {
  struct transfer* transfer = context;
  NSString* line = [[[NSString alloc] initWithBytes:bytes length:size * count
                                           encoding:NSISOLatin1StringEncoding] autorelease];
  NSCharacterSet* space = [NSCharacterSet whitespaceAndNewlineCharacterSet];
  NSRange colon = [line rangeOfString:@":"];

  transfer->received += size * count;

  if ([line hasPrefix:@"HTTP/"]) {
    [transfer->fields removeAllObjects];
  } else if (colon.location != NSNotFound) {
    NSString* name = [[line substringToIndex:colon.location] stringByTrimmingCharactersInSet:space];
    NSString* value = [[line substringFromIndex:colon.location + 1] stringByTrimmingCharactersInSet:space];
    NSString* old = field_name(transfer->fields, name);

    // curl has decoded the chunks, and macOS reports that.
    if ([name caseInsensitiveCompare:@"Transfer-Encoding"] == NSOrderedSame &&
        [value caseInsensitiveCompare:@"chunked"] == NSOrderedSame)
      value = @"Identity";

    if (old)
      transfer->fields[old] = [NSString stringWithFormat:@"%@, %@", transfer->fields[old], value];
    else
      transfer->fields[name] = value;
  }

  return size * count;
}

static NSInteger error_code(CURLcode code) {
  switch (code) {
    case CURLE_URL_MALFORMAT:
      return NSURLErrorBadURL;
    case CURLE_UNSUPPORTED_PROTOCOL:
      return NSURLErrorUnsupportedURL;
    case CURLE_COULDNT_RESOLVE_HOST:
      return NSURLErrorCannotFindHost;
    case CURLE_COULDNT_CONNECT:
      return NSURLErrorCannotConnectToHost;
    case CURLE_OPERATION_TIMEDOUT:
      return NSURLErrorTimedOut;
    case CURLE_GOT_NOTHING:
    case CURLE_PARTIAL_FILE:
    case CURLE_RECV_ERROR:
    case CURLE_SEND_ERROR:
      return NSURLErrorNetworkConnectionLost;
    case CURLE_BAD_CONTENT_ENCODING:
      return NSURLErrorCannotDecodeContentData;
    case CURLE_SSL_CONNECT_ERROR:
      return NSURLErrorSecureConnectionFailed;
    case CURLE_PEER_FAILED_VERIFICATION:
      return NSURLErrorServerCertificateUntrusted;
    default:
      return NSURLErrorUnknown;
  }
}

static double monotonic_time(void) {
  struct timespec now;

  clock_gettime(CLOCK_MONOTONIC, &now);
  return now.tv_sec + now.tv_nsec / 1e9;
}

// Runs the transfer of HANDLE. LIMIT is the time in seconds that it may go without sending or receiving anything.
static CURLcode perform(const struct curl* curl, CURL* handle, const struct transfer* transfer, double limit) {
  CURLM* multi = curl->multi_init();
  CURLcode result = CURLE_FAILED_INIT;

  if (!multi)
    return result;

  if (curl->multi_add(multi, handle) == CURLM_OK) {
    double last = monotonic_time();
    curl_off_t sent = 0;
    uint64_t received = 0;
    int running = 1;

    while (curl->multi_perform(multi, &running) == CURLM_OK && running) {
      curl_off_t up = 0;
      double now = monotonic_time();

      curl->getinfo(handle, CURLINFO_SIZE_UPLOAD_T, &up);
      if (up != sent || transfer->received != received) {
        sent = up;
        received = transfer->received;
        last = now;
      }

      double left = last + limit - now;
      if (left <= 0) {
        result = CURLE_OPERATION_TIMEDOUT;
        break;
      }

      if (curl->multi_poll(multi, NULL, 0, left < 1 ? (int)ceil(left * 1000) : 1000, NULL) != CURLM_OK)
        break;
    }

    int queued = 0;
    CURLMsg* message = running ? NULL : curl->multi_info(multi, &queued);
    if (message && message->msg == CURLMSG_DONE)
      result = message->data.result;

    curl->multi_remove(multi, handle);
  }

  curl->multi_cleanup(multi);
  return result;
}

static BOOL add_line(const struct curl* curl, struct curl_slist** list, NSString* line) {
  struct curl_slist* grown = curl->append(*list, [line cStringUsingEncoding:NSISOLatin1StringEncoding]);

  if (grown)
    *list = grown;

  return grown != NULL;
}

// TEXT up to its first character that is not in Latin-1, which is what macOS sends of a field.
static NSString* latin1_prefix(NSString* text) {
  for (NSUInteger i = 0; i < text.length; i++)
    if ([text characterAtIndex:i] > 0xff)
      return [text substringToIndex:i];

  return text;
}

// The header fields of the request as curl takes them, or NO without memory. A field with a line break or a NUL is
// not sent; macOS sends a name with a line break as it is, and its request with a NUL only times out. The fields that
// describe the framing of the body are not sent either: curl derives them from the body.
static BOOL add_fields(const struct curl* curl, struct curl_slist** list, NSURLRequest* request) {
  NSDictionary* fields = request.allHTTPHeaderFields;

  for (NSString* field in fields) {
    NSString* name = latin1_prefix(field);
    NSString* value = fields[field];

    if (!is_field_value(name) || !is_field_value(value))
      continue;

    value = latin1_prefix(value);

    // A name can have a colon, so this is what a server would take for the name.
    NSString* bare = [[name componentsSeparatedByString:@":"][0]
        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];

    if ([bare caseInsensitiveCompare:@"Content-Length"] == NSOrderedSame ||
        [bare caseInsensitiveCompare:@"Transfer-Encoding"] == NSOrderedSame)
      continue;

    // "Name;" is how curl takes a field with an empty value.
    if (!add_line(curl, list, value.length ? [NSString stringWithFormat:@"%@: %@", name, value]
                                           : [NSString stringWithFormat:@"%@;", name]))
      return NO;
  }

  // curl would give every body the type of a form; macOS only that of a POST with a body.
  if (!([request.HTTPMethod isEqualToString:@"POST"] && request.HTTPBody) && !field_name(fields, @"Content-Type") &&
      !add_line(curl, list, @"Content-Type:"))
    return NO;

  return add_line(curl, list, @"Expect:");
}

// One request and its response, without following a redirect. Returns the data and sets RESPONSE, and TARGET to
// where the server redirects to, or returns nil and sets ERROR.
static NSData* exchange(const struct curl* curl, NSURLRequest* request, NSHTTPURLResponse** response, NSURL** target,
                        NSError** error) {
  CURL* handle = curl->init();
  struct curl_slist* list = NULL;
  struct transfer transfer = {.fields = [NSMutableDictionary dictionary]};
  NSString* method = request.HTTPMethod;
  NSData* body = request.HTTPBody;
  BOOL post = [method isEqualToString:@"POST"];
  // The time limit of a request is one without any data, not one for the whole transfer.
  double limit = request.timeoutInterval > 0 ? fmin(request.timeoutInterval, 1e8) : 60;
  NSData* result = nil;
  CURLcode code = CURLE_OUT_OF_MEMORY;
  BOOL set = handle != NULL;

#define SET(option, value) (set = set && curl->setopt(handle, option, value) == CURLE_OK)
  SET(CURLOPT_URL, request.URL.absoluteString.UTF8String);
  SET(CURLOPT_PROTOCOLS_STR, "http,https");
  SET(CURLOPT_PROXY, ""); // macOS does not read the proxy variables of the environment
  SET(CURLOPT_NOSIGNAL, 1L);
  SET(CURLOPT_ACCEPT_ENCODING, "");
  SET(CURLOPT_CONNECTTIMEOUT_MS, (long)ceil(limit * 1000));
  SET(CURLOPT_WRITEFUNCTION, take_body);
  SET(CURLOPT_WRITEDATA, &transfer);
  SET(CURLOPT_HEADERFUNCTION, take_header);
  SET(CURLOPT_HEADERDATA, &transfer);

  if ([method isEqualToString:@"HEAD"]) {
    SET(CURLOPT_NOBODY, 1L);
  } else if (body || post) {
    SET(CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body.length);
    SET(CURLOPT_POSTFIELDS, body.length ? (const char*)body.bytes : "");
    if (!post)
      SET(CURLOPT_CUSTOMREQUEST, method.UTF8String);
  } else if (![method isEqualToString:@"GET"]) {
    SET(CURLOPT_CUSTOMREQUEST, method.UTF8String);
  }

  if (!is_token(method)) {
    code = CURLE_BAD_FUNCTION_ARGUMENT;
  } else if (set && add_fields(curl, &list, request)) {
    SET(CURLOPT_HTTPHEADER, list);
    if (set)
      code = perform(curl, handle, &transfer, limit);
  }
#undef SET

  if (code == CURLE_OK) {
    long status = 0;
    char* location = NULL;

    curl->getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    curl->getinfo(handle, CURLINFO_REDIRECT_URL, &location);
    *target = location ? [NSURL URLWithString:@(location)] : nil;
    *response = [[[NSHTTPURLResponse alloc] initWithURL:request.URL
                                             statusCode:status
                                            HTTPVersion:nil
                                           headerFields:transfer.fields] autorelease];
    if (transfer.length) {
      result = [NSData dataWithBytesNoCopy:transfer.bytes length:transfer.length freeWhenDone:YES];
      transfer.bytes = NULL;
    } else {
      result = [NSData data];
    }
  } else if (error) {
    *error = transfer.full
                 ? load_error(NSURLErrorDataLengthExceedsMaximum, request.URL, "no memory for the response")
                 : load_error(error_code(code), request.URL, curl->strerror(code));
  }

  free(transfer.bytes);
  curl->free_list(list);
  if (handle)
    curl->cleanup(handle);
  return result;
}

static NSData* load(const struct curl* curl, NSURLRequest* request, NSURLResponse** response, NSError** error) {
  for (int redirects = 0;; redirects++) {
    NSHTTPURLResponse* http = nil;
    NSURL* target = nil;
    NSData* data = exchange(curl, request, &http, &target, error);

    if (!data)
      return nil;

    NSURLRequest* next = target ? redirected(request, http.statusCode, target) : nil;

    if (!next) {
      if (response)
        *response = http;
      return data;
    }

    if (redirects == MAX_REDIRECTS) {
      if (error)
        *error = load_error(NSURLErrorHTTPTooManyRedirects, next.URL, "too many redirects");
      return nil;
    }

    request = next;
  }
}
#endif

EXPORT
@implementation NSURLConnection

+ (BOOL)canHandleRequest:(NSURLRequest*)request {
  NSString* scheme = request.URL.scheme.lowercaseString;

  return [scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"];
}

+ (NSData*)sendSynchronousRequest:(NSURLRequest*)request
                returningResponse:(NSURLResponse**)response
                            error:(NSError**)error {
  if (response)
    *response = nil;
  if (error)
    *error = nil;

  if (![self canHandleRequest:request]) {
    if (error)
      *error = load_error(NSURLErrorUnsupportedURL, request.URL, "unsupported URL");
    return nil;
  }

#ifdef HAVE_CURL
  const struct curl* curl = load_curl();

  if (curl)
    return load(curl, request, response, error);
#endif

  if (error)
    *error = load_error(NSURLErrorCannotConnectToHost, request.URL, "this runtime has no libcurl");
  return nil;
}

@end
