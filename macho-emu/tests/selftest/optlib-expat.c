// A program that links /usr/lib/libexpat.1.dylib (OPTLIBS=expat): parse a document in pieces and report an error.
// SDKs without expat.h get declarations here. The exit code is the number of the first failed check.
#include <string.h>

#if __has_include(<expat.h>)
#include <expat.h>
#else
typedef struct XML_ParserStruct* XML_Parser;
extern XML_Parser XML_ParserCreate(const char*);
extern void XML_ParserFree(XML_Parser);
extern void XML_SetUserData(XML_Parser, void*);
extern void XML_SetElementHandler(XML_Parser, void (*)(void*, const char*, const char**), void (*)(void*, const char*));
extern void XML_SetCharacterDataHandler(XML_Parser, void (*)(void*, const char*, int));
extern int XML_Parse(XML_Parser, const char*, int, int);
extern int XML_GetErrorCode(XML_Parser);
extern unsigned long XML_GetCurrentLineNumber(XML_Parser);
#define XML_STATUS_ERROR 0
#define XML_STATUS_OK 1
#endif

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static char seen[256];

static void start(void* d, const char* name, const char** atts) {
  (void)d;
  strcat(seen, "<");
  strcat(seen, name);
  for (int i = 0; atts[i]; i += 2) {
    strcat(seen, " ");
    strcat(seen, atts[i]);
    strcat(seen, "=");
    strcat(seen, atts[i + 1]);
  }
  strcat(seen, ">");
}

static void end(void* d, const char* name) {
  (void)d;
  strcat(seen, "</");
  strcat(seen, name);
  strcat(seen, ">");
}

static void text(void* d, const char* s, int len) {
  (void)d;
  strncat(seen, s, len);
}

int main(void) {
  static const char doc[] = "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><a x='1'><b>Gr\xfc\xdf" "e &amp; so</b></a>";
  XML_Parser p = XML_ParserCreate(0);

  CHECK(p);
  XML_SetElementHandler(p, start, end);
  XML_SetCharacterDataHandler(p, text);
  int half = (int)sizeof doc / 2;
  CHECK(XML_Parse(p, doc, half, 0) == XML_STATUS_OK);
  CHECK(XML_Parse(p, doc + half, (int)strlen(doc) - half, 1) == XML_STATUS_OK);
  CHECK(!strcmp(seen, "<a x=1><b>Gr\xc3\xbc\xc3\x9f" "e & so</b></a>"));
  XML_ParserFree(p);
  p = XML_ParserCreate(0);
  CHECK(XML_Parse(p, "<a>\n</b>", 8, 1) == XML_STATUS_ERROR);
  CHECK(XML_GetErrorCode(p) == 7 /* XML_ERROR_TAG_MISMATCH */ && XML_GetCurrentLineNumber(p) == 2);
  XML_ParserFree(p);
  return 0;
}
