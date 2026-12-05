#include "core/Diagnostics.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
namespace levibatone::core::v23::detail {std::uint64_t nowMs(){return 12345;}}
int main(int argc,char** argv){
 if(argc!=2)return 2;
 try{
  auto path=std::filesystem::path(argv[1]);
  if(!levibatone::core::setDiagnosticFile(path))throw std::runtime_error("cannot create diagnostics");
  levibatone::core::diagnosticEvent("test","quote \" and backslash \\ and newline\n",7,9);
  std::string unicode="a";for(int i=0;i<2000;++i)unicode+="á";
  levibatone::core::diagnosticEvent("unicode",unicode);
  const std::string mixed="ok:"+std::string("\xff",1)+";"+std::string("\xed\xa0\x80",3)+";valid:😀";
  levibatone::core::diagnosticEvent("mixed",mixed);

  if(!levibatone::core::setDiagnosticFile({}))return 1;
  // Failure to open a diagnostics path must not escape into the game.
  if(levibatone::core::setDiagnosticFile("/proc/leviclef-test/events.jsonl"))return 1;
  levibatone::core::diagnosticEvent("disabled","still safe");
  std::cout<<"diagnostics escaping/unicode/unavailable storage: passed\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
