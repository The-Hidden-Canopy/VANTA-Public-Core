#include "vanta/project/json.hpp"
#include "vanta/ui/text.hpp"
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

void require(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
int main(){try{
 namespace j=vanta::project::json;
 auto r=j::parse(R"({"max":18446744073709551615,"unicode":"\uD83D\uDE00","items":[true,null,-1.25]})");
 require(r.parsed(),"valid JSON");
 require(r.value->find("max")->as_uint64()==std::numeric_limits<std::uint64_t>::max(),"integer precision");
 require(*r.value->find("unicode")->as_string()=="\xF0\x9F\x98\x80","surrogate pair");
 require(j::parse(j::write(*r.value)).parsed(),"round trip");
 require(j::parse("\"caf\xC3\xA9\"").parsed(),"raw UTF-8 text");
 for(const auto* invalid:{"\x80","\xC0\x80","\xC2","\xE0\x80\x80","\xED\xA0\x80","\xF0\x80\x80\x80","\xF4\x90\x80\x80","\xF5\x80\x80\x80"})
   require(!j::parse(std::string("\"")+invalid+"\"").parsed(),"invalid raw UTF-8 accepted");

 for(const auto* bad:{"{\"a\":1,\"a\":2}","[1,]","01","1e","NaN","\"\\uD800\"","\"\\uDC00\"","true false","{]"})
   require(!j::parse(bad).parsed(),"invalid JSON accepted");
 require(!j::parse(std::string(70,'[')+"0"+std::string(70,']')).parsed(),"depth cap");
 require(!j::Value::real(std::numeric_limits<float>::infinity()),"finite numbers only");
 require(!j::Value::number_text("18446744073709551616").as_uint64(),"integer overflow");
 j::Value obj=j::Value::object();obj.set("x",j::Value::integer(1));obj.set("x",j::Value::integer(2));
 require(obj.find("x")->as_uint64()==2 && obj.erase("x") && !obj.find("x"),"object mutation");
 using namespace vanta::ui;
 TextBuffer text(U"abc",2,8);require(text.set_selection({3,3}),"selection");
 require(text.insert(U"d") && text.text()==U"abcd","insert");
 require(text.undo() && text.text()==U"abc" && text.redo() && text.text()==U"abcd","history");
 require(!text.insert(U"12345") && text.text()==U"abcd","size cap");
 require(!text.set_selection({0,999}),"selection bound");
 require(text.set_composition({true,U"X",1}) && text.text()==U"abcd","IME staging");
 require(text.commit_composition() && text.text()==U"abcdX","IME commit");
 require(text.backspace() && text.text()==U"abcd","backspace");
 require(text.set_selection({1,3}) && text.insert(U"_") && text.text()==U"a_d","replace selection");
 require(text.undo() && text.insert(U"Z") && !text.can_redo(),"branch clears redo");
 std::cout<<"JSON and text tests passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
