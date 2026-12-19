# Test data for base/xml/element: documents, and the tree that Python's
# xml.etree.ElementTree reads from them as a text dump (name, attributes in
# document order and the text of the element without its children, trimmed;
# one line for each element, indented by depth). A document that
# ElementTree refuses must be refused by the reader, too.

import xml.etree.ElementTree as ET

from . import common


def dump(element, depth=0, lines=None):
    if lines is None:
        lines = []
    text = (element.text or "") + "".join(c.tail or "" for c in element)
    text = text.strip().replace("\n", "\\n").replace("\t", "\\t")
    line = "  " * depth + element.tag
    for key, value in element.attrib.items():
        line += " %s=\"%s\"" % (key, value.replace("\n", "\\n"))
    if text:
        line += ": " + text
    lines.append(line)
    for child in element:
        dump(child, depth + 1, lines)
    return lines


VALID = {
    "simple": b"<a><b>text</b><c/></a>",
    "declaration": b'<?xml version="1.0" encoding="UTF-8"?>\n<a>x</a>\n',
    "standalone": b'<?xml version="1.0" encoding="UTF-8" '
                  b'standalone="yes"?><xar><toc/></xar>',
    "bom": b"\xef\xbb\xbf<a>x</a>",
    "attributes": b"<a x='1' y=\"two words\" z = \"&lt;&amp;&gt;\"/>",
    "attribute-whitespace": b"<a x=\"a\tb\nc\"/>",
    "entities": b"<a>&lt;tag&gt; &amp; &quot;q&quot; &apos;s&apos;</a>",
    "character-references": b"<a>&#65;&#x42;&#xe9;&#x20AC;&#128512;</a>",
    "cdata": b"<a><![CDATA[<not a tag> & more]]>tail</a>",
    "comments": b"<!-- before --><a><!-- inside -->x<!-- - -->y</a><!-- after -->",
    "processing-instruction": b"<?pi data?><a><?inside x?>z</a><?after?>",
    "doctype": b'<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" '
               b'"http://www.apple.com/DTDs/PropertyList-1.0.dtd">'
               b"<plist version=\"1.0\"><dict/></plist>",
    "doctype-subset": b"<!DOCTYPE a [ <!ELEMENT a (#PCDATA)> ]><a>x</a>",
    "whitespace": b"  \n<a>\n  <b>  one  </b>\n  <b>two</b>\n</a>\n  ",
    "mixed": b"<a>one<b/>two<b/>three</a>",
    "utf8": "<a name=\"caf\u00e9\">\u00fcber \u20ac</a>".encode("utf-8"),
    "names": b"<_a-b.c x-y.z='1'><e1/></_a-b.c>",
    "deep": b"<a>" * 60 + b"x" + b"</a>" * 60,
    "empty-text": b"<a></a>",
    "end-tag-space": b"<a>x</a >",
    "toc": (b'<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
            b"<xar><toc><creation-time>2026-11-30T07:17:25</creation-time>"
            b'<checksum style="sha1"><offset>0</offset><size>20</size>'
            b'</checksum><file id="2"><data><length>301</length><offset>1'
            b"</offset></data><FinderCreateTime><time>1900-01-00T00:57:36"
            b"</time></FinderCreateTime><name>Metadata</name></file>"
            b"</toc></xar>"),
    # The XML files of Xcode, as it writes them.
    "xcode-workspace": b'<?xml version="1.0" encoding="UTF-8"?>\n'
                       b"<Workspace\n   version = \"1.0\">\n   <FileRef\n"
                       b"      location = \"group:App/App.xcodeproj\">\n"
                       b"   </FileRef>\n   <Group\n"
                       b"      location = \"container:Libs\"\n"
                       b"      name = \"Libs\">\n   </Group>\n</Workspace>\n",
    "xcode-scheme": b'<?xml version="1.0" encoding="UTF-8"?>\n'
                    b"<Scheme\n   LastUpgradeVersion = \"1500\"\n"
                    b"   version = \"1.7\">\n   <BuildAction\n"
                    b"      parallelizeBuildables = \"YES\"\n"
                    b"      buildImplicitDependencies = \"YES\">\n"
                    b"      <PreActions>\n         <ExecutionAction\n"
                    b"            ActionType = \"Xcode.IDEStandardExecutionActions"
                    b".ExecutionActionType.ShellScriptAction\">\n"
                    b"            <ActionContent\n"
                    b"               title = \"Run Script\"\n"
                    b"               scriptText = \"echo &quot;a &amp; b&quot;&#10;"
                    b"exit 0\">\n            </ActionContent>\n"
                    b"         </ExecutionAction>\n      </PreActions>\n"
                    b"   </BuildAction>\n   <LaunchAction\n"
                    b"      buildConfiguration = \"Debug\">\n"
                    b"   </LaunchAction>\n</Scheme>\n",
}

INVALID = {
    "empty": b"",
    "only-space": b"   \n",
    "no-root": b"<?xml version=\"1.0\"?>",
    "text-only": b"hello",
    "unclosed": b"<a><b></a>",
    "mismatch": b"<a></b>",
    "truncated-tag": b"<a",
    "truncated-text": b"<a>text",
    "two-roots": b"<a/><b/>",
    "text-after-root": b"<a/>x",
    "unknown-entity": b"<a>&nbsp;</a>",
    "unterminated-entity": b"<a>&amp</a>",
    "bad-reference": b"<a>&#xZZ;</a>",
    "reference-zero": b"<a>&#0;</a>",
    "reference-too-large": b"<a>&#x110000;</a>",
    "reference-surrogate": b"<a>&#xD800;</a>",
    "duplicate-attribute": b"<a x='1' x='2'/>",
    "unquoted-attribute": b"<a x=1/>",
    "no-attribute-value": b"<a x/>",
    "lt-in-attribute": b"<a x='<'/>",
    "unterminated-attribute": b"<a x='1/>",
    "no-space-between-attributes": b"<a x='1'y='2'/>",
    "unterminated-comment": b"<a><!-- x</a>",
    "unterminated-cdata": b"<a><![CDATA[x</a>",
    "bad-end-tag": b"<a>x</a",
    "slash": b"<a/ >",
    "bad-name": b"<1a/>",
    "bad-reference-grammar": b"<a>&#x0x41;</a>",
    "reference-non-character": b"<a>&#xFFFE;</a>",
    "doctype-after-root": b"<a/><!DOCTYPE a>",
    "doctype-in-element": b"<a><!DOCTYPE a></a>",
    "short-comment": b"<!--><a/>",
    "too-deep": b"<a>" * 100 + b"</a>" * 100,
    "unterminated-pi": b"<a/><?pi",
}


def write(directory):
    m = common.Manifest(directory)
    for name, data in sorted(VALID.items()):
        tree = ET.fromstring(data)
        m.add(name, "xml", data, ("\n".join(dump(tree)) + "\n").encode("utf-8"))
    for name, data in sorted(INVALID.items()):
        try:
            ET.fromstring(data)
        except ET.ParseError:
            pass
        else:
            # "too-deep" is not an error of XML, only of the reader.
            assert name == "too-deep", name
        m.add("invalid-" + name, "xml", data, None)
    m.close()
