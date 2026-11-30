#include "Diagnostics.hpp"
#include "NativeUiClock.hpp"
#include <fstream>
#include <algorithm>
#include <mutex>
#include <string>
#ifdef __ANDROID__
#include <android/log.h>
#endif
namespace levibatone::core {
namespace {
std::mutex traceMutex;
std::filesystem::path tracePath;
constexpr std::uintmax_t maxBytes=1024*1024;
std::string escaped(std::string_view value){
 std::string result;constexpr char hex[]="0123456789abcdef";
 auto length=std::min<std::size_t>(value.size(),2048);
 if(length<value.size())while(length&&((static_cast<unsigned char>(value[length])&0xc0)==0x80))--length;
 for(unsigned char c:value.substr(0,length)){
  if(c=='"'||c=='\\'){result+='\\';result+=static_cast<char>(c);}
  else if(c<32){result+="\\u00";result+=hex[c>>4];result+=hex[c&15];}
  else result+=static_cast<char>(c);
 }
 return result;
}
}
bool setDiagnosticFile(const std::filesystem::path& path) noexcept {
 try{
  std::lock_guard lock(traceMutex);tracePath.clear();
  if(path.empty())return true;
  std::error_code ec;if(!path.parent_path().empty())std::filesystem::create_directories(path.parent_path(),ec);
  if(ec)return false;
  std::ofstream file(path,std::ios::app|std::ios::binary);if(!file)return false;
  tracePath=path;return true;
 }catch(...){return false;}
}
void diagnosticEvent(std::string_view category,std::string_view message,std::uint64_t request,std::uint64_t generation) noexcept {
 try{
  const auto line="{\"time_ms\":"+std::to_string(v23::detail::nowMs())+
   ",\"category\":\""+escaped(category)+"\",\"message\":\""+escaped(message)+
   "\",\"request_id\":"+std::to_string(request)+",\"screen_generation\":"+std::to_string(generation)+"}\n";
#ifdef __ANDROID__
  __android_log_write(ANDROID_LOG_INFO,"LeviClef",line.c_str());
#endif
  std::lock_guard lock(traceMutex);if(tracePath.empty())return;
  std::error_code ec;auto size=std::filesystem::file_size(tracePath,ec);
  if(!ec&&size+line.size()>maxBytes){
   auto previous=tracePath;previous+=".previous";
   std::filesystem::remove(previous,ec);ec.clear();std::filesystem::rename(tracePath,previous,ec);
   if(ec)return;
  }
  std::ofstream file(tracePath,std::ios::app|std::ios::binary);file.write(line.data(),static_cast<std::streamsize>(line.size()));file.flush();
 }catch(...){/* Observability must not change gameplay or error handling. */}
}
}
