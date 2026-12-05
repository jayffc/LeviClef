#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace levibatone::bot {
inline bool readStructureFile(const std::filesystem::path& directory,
    const std::filesystem::path& requested,std::vector<std::uint8_t>& bytes,
    std::string& error,std::streamoff maximum=16*1024*1024){
    namespace fs=std::filesystem;
    bytes.clear();error.clear();
    if(requested.empty()||requested.has_root_path()){
        error="use a file inside the structures directory";return false;
    }
    std::error_code ec;
    const auto root=fs::canonical(directory,ec);
    if(ec){error="structures directory is unavailable";return false;}
    const auto file=fs::canonical(root/requested,ec);
    if(ec){error="structure file not found";return false;}
    const auto relative=file.lexically_relative(root);
    if(relative.empty()||relative=="."||*relative.begin()==".."||
       !fs::is_regular_file(file,ec)||ec){
        error="structure must be a regular file inside its directory";return false;
    }
    std::ifstream input(file,std::ios::binary|std::ios::ate);
    if(!input){error="unable to open structure file";return false;}
    const std::streamoff length=input.tellg();
    if(length<=0||length>maximum){error="invalid structure file size";return false;}
    std::vector<std::uint8_t> staged(static_cast<std::size_t>(length));
    if(!input.seekg(0)||!input.read(reinterpret_cast<char*>(staged.data()),length)){
        error="structure file could not be read completely";return false;
    }
    bytes.swap(staged);
    return true;
}
}
