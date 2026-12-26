//--- cf-ports-proc.c
/* A child process sends requests to a CFMessagePort of its parent, which it finds by its name. */
#include <CoreFoundation/CoreFoundation.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
static int requests;

static CFDataRef answer(CFMessagePortRef port, SInt32 id, CFDataRef data, void* info) {
  requests++;
  if (id == 9)
    CFRunLoopStop(CFRunLoopGetCurrent());
  return CFDataCreate(NULL, (const UInt8*)"answer", 6);
}

static int child(CFStringRef name) {
  CFMessagePortRef port = CFMessagePortCreateRemote(NULL, name);

  if (!port) {
    puts("child: no port");
    return 1;
  }
  for (int i = 0; i < 10; i++) {
    CFDataRef data = CFDataCreate(NULL, (const UInt8*)"question", 8), reply = NULL;
    SInt32 r = CFMessagePortSendRequest(port, i, data, 10, 10, kCFRunLoopDefaultMode, &reply);
    if (r || !reply || CFDataGetLength(reply) != 6 || memcmp(CFDataGetBytePtr(reply), "answer", 6))
      printf("child: request %d: %d\n", i, (int)r);
  }
  puts("child: done");
  return 0;
}

int main(int argc, char** argv) {
  char text[64];
  char* args[] = {argv[0], "child", text, NULL};
  int status = -1;
  pid_t pid;

  if (argc > 2 && !strcmp(argv[1], "child"))
    return child(CFStringCreateWithCString(NULL, argv[2], kCFStringEncodingUTF8));
  snprintf(text, sizeof text, "macho-run.cf-ports-proc.%d", getpid());
  CFMessagePortRef port =
      CFMessagePortCreateLocal(NULL, CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8), answer, NULL, NULL);
  CFRunLoopAddSource(CFRunLoopGetCurrent(), CFMessagePortCreateRunLoopSource(NULL, port, 0), kCFRunLoopDefaultMode);
  if (posix_spawn(&pid, argv[0], NULL, NULL, args, environ))
    return 1;
  CFRunLoopRunInMode(kCFRunLoopDefaultMode, 30, false);
  waitpid(pid, &status, 0);
  printf("requests %d, child %d\n", requests, status);
  return 0;
}
//--- cf-ports-proc.expected
child: done
requests 10, child 0
