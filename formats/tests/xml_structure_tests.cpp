#include "vanta/formats/xml_structure.hpp"
#include <cstdlib>
#include <iostream>
using namespace vanta::formats;
void check(bool ok) { if (!ok) { std::cerr << "XML test failed\n"; std::exit(1); } }
void reject(std::string_view text, XmlStructureLimits limits = {}) {
    std::string error;
    check(!parse_xml_structure(text, limits, error)); check(!error.empty());
}
int main() {
    std::string error = "old";
    auto parsed = parse_xml_structure("<?xml version='1.0'?><!-- config --><root a='1' b=\"two\"><child/><next> \n </next></root>", {}, error);
    check(parsed.has_value() && error.empty());
    check(parsed->size() == 5 && parsed->front().name == "root");
    check(parsed->front().attributes.size() == 2 && parsed->front().attributes[1].second == "two");
    check((*parsed)[1].self_closing && parsed->back().closing);
    for (const std::string_view text : {"", " ", "<a>", "</a>", "<a></b>", "<a/><b/>",
         "<a>text</a>", "<a x='&amp;'/>", "<a x='<bad'/>", "<a x='1'x='2'/>",
         "<a x='1' x='2'/>", "<a x=1/>", "<a x='1/>", "<a/ >", "< a/>",
         "<1a/>", "<a 1x='1'/>", "<a:b/>", "<a x:y='v'/>", "<!DOCTYPE a><a/>",
         "<![CDATA[x]]><a/>", "<!-- a -- b --><a/>", "<!-- unfinished", "<?unfinished",
         "<a></a x='1'>", "<a></a/>", "<a/><", "<a>"}) reject(text);
    reject(std::string("<a x='\0'/>", 10));
    reject("<a x='\x7f'/>"); reject("<a x='\xc3\xa9'/>"); reject("<a>\v</a>");
    XmlStructureLimits lim;
    lim.max_document_bytes = 3; reject("<a/>", lim);
    lim = {}; lim.max_tokens = 1; reject("<a></a>", lim);
    lim.max_tokens = 2; check(parse_xml_structure("<a></a>", lim, error).has_value());
    lim = {}; lim.max_depth = 1; reject("<a><b/></a>", lim);
    check(parse_xml_structure("<a/>", lim, error).has_value());
    lim.max_depth = 0; reject("<a/>", lim);
    lim = {}; lim.max_attributes = 0; reject("<a x='y'/>", lim);
    check(parse_xml_structure("<a/>", lim, error).has_value());
    lim.max_attributes = 1; check(parse_xml_structure("<a x='y'/>", lim, error).has_value());
    reject("<a x='1' y='2'/>", lim);
    std::string nesting;
    for (int i = 0; i < 65; ++i) nesting += "<a>";
    for (int i = 0; i < 65; ++i) nesting += "</a>";
    reject(nesting);
    std::string attributes = "<a";
    for (int i = 0; i < 65; ++i) attributes += " a" + std::to_string(i) + "='x'";
    attributes += "/>"; reject(attributes);
    const std::string doc = "<root a='1'><child/></root>";
    for (std::size_t i = 0; i < doc.size(); ++i) reject(std::string_view(doc).substr(0, i));
    unsigned state = 77;
    for (int i = 0; i < 4000; ++i) {
        auto text = doc; state = state * 1664525U + 1013904223U;
        text[state % text.size()] = static_cast<char>(state >> 24);
        (void)parse_xml_structure(text, {}, error);
    }
    std::cout << "XML structure tests passed\n";
}
