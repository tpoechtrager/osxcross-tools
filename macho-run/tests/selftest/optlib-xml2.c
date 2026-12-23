// A program that links /usr/lib/libxml2.2.dylib (OPTLIBS=xml2): parse a document, evaluate XPath, validate against a
// schema, parse HTML and write the tree. The exit code is the number of the first failed check.
#include <libxml/HTMLparser.h>
#include <libxml/parser.h>
#include <libxml/xmlschemas.h>
#include <libxml/xmlwriter.h>
#include <libxml/xpath.h>
#include <string.h>

static int n;
#define CHECK(c)   \
  do {             \
    n++;           \
    if (!(c))      \
      return n;    \
  } while (0)

static void quiet(void* ctx, const char* msg, ...) {
  (void)ctx;
  (void)msg;
}

static int valid(xmlSchemaPtr schema, const char* text) {
  xmlDocPtr d = xmlReadMemory(text, (int)strlen(text), "v.xml", 0, 0);
  xmlSchemaValidCtxtPtr v = xmlSchemaNewValidCtxt(schema);
  int r = d && v ? xmlSchemaValidateDoc(v, d) : -1;

  xmlSchemaFreeValidCtxt(v);
  xmlFreeDoc(d);
  return r;
}

int main(void) {
  LIBXML_TEST_VERSION
  xmlSetGenericErrorFunc(0, quiet);
  static const char doc[] =
      "<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><list><item n=\"1\">Gr\xfc\xdf"
      "e</item><item n=\"2\">two</item></list>";
  xmlDocPtr d = xmlReadMemory(doc, (int)strlen(doc), "t.xml", 0, 0);
  CHECK(d);
  xmlNodePtr root = xmlDocGetRootElement(d);
  CHECK(root && !xmlStrcmp(root->name, BAD_CAST "list") && xmlChildElementCount(root) == 2);

  xmlXPathContextPtr x = xmlXPathNewContext(d);
  xmlXPathObjectPtr o = xmlXPathEvalExpression(BAD_CAST "string(/list/item[@n=1])", x);
  CHECK(o && o->type == XPATH_STRING && !strcmp((char*)o->stringval, "Gr\xc3\xbc\xc3\x9f" "e"));
  xmlXPathFreeObject(o);
  o = xmlXPathEvalExpression(BAD_CAST "sum(//@n)", x);
  CHECK(o && o->floatval == 3.0);
  xmlXPathFreeObject(o);
  xmlXPathFreeContext(x);

  xmlChar* out = 0;
  int len = 0;
  xmlDocDumpMemoryEnc(d, &out, &len, "UTF-8");
  CHECK(out && strstr((char*)out, "Gr\xc3\xbc\xc3\x9f" "e</item>"));
  xmlFree(out);
  xmlFreeDoc(d);
  CHECK(!xmlReadMemory("<a></b>", 7, "bad.xml", 0, XML_PARSE_NOERROR | XML_PARSE_NOWARNING));

  static const char xsd[] =
      "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\"><xs:element name=\"n\" type=\"xs:int\"/></xs:schema>";
  xmlSchemaParserCtxtPtr sp = xmlSchemaNewMemParserCtxt(xsd, (int)strlen(xsd));
  xmlSchemaPtr schema = xmlSchemaParse(sp);
  CHECK(schema);
  CHECK(valid(schema, "<n>42</n>") == 0 && valid(schema, "<n>x</n>") > 0);
  xmlSchemaFree(schema);
  xmlSchemaFreeParserCtxt(sp);

  htmlDocPtr h = htmlReadMemory("<p>a<br>b", 9, "p.html", 0, HTML_PARSE_NOERROR);
  CHECK(h && xmlDocGetRootElement(h) && !xmlStrcmp(xmlDocGetRootElement(h)->name, BAD_CAST "html"));
  xmlFreeDoc(h);

  xmlBufferPtr b = xmlBufferCreate();
  xmlTextWriterPtr w = xmlNewTextWriterMemory(b, 0);
  CHECK(w);
  xmlTextWriterStartElement(w, BAD_CAST "r");
  xmlTextWriterWriteAttribute(w, BAD_CAST "a", BAD_CAST "<>");
  xmlTextWriterEndElement(w);
  xmlFreeTextWriter(w);
  CHECK(!strcmp((char*)xmlBufferContent(b), "<r a=\"&lt;&gt;\"/>"));
  xmlBufferFree(b);
  xmlCleanupParser();
  return 0;
}
