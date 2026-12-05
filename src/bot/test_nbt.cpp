// Assert-based self-check for the .mcstructure NBT parser (host-side test).
// Build & run: clang++ -std=c++20 src/bot/Nbt.cpp src/bot/test_nbt.cpp -Isrc -o nbt_test && ./nbt_test
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "Mcstructure.hpp"
#include "StructureFile.hpp"
#include <chrono>

using namespace levibatone::bot::nbt;

static void put16(std::vector<std::uint8_t> &b, std::uint16_t v) {
    b.push_back(v & 0xFF);
    b.push_back(v >> 8);
}

static void put32(std::vector<std::uint8_t> &b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back((v >> (8 * i)) & 0xFF);
}

static void putStr(std::vector<std::uint8_t> &b, const std::string &s) {
    put16(b, static_cast<std::uint16_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
}

// Structure 2x1x2: palette [stone, air], layer0 indices [0, 1, 0, 0],
// second layer all -1. Origin [10, 64, -20].
static std::vector<std::uint8_t> makeStructure(bool wrapped=true,bool intArray=true,bool secondLayer=true) {
    std::vector<std::uint8_t> b;
    b.push_back(10); // TAG_Compound root
    putStr(b, "");
    // "size" IntArray [2,1,2]
    b.push_back(11);
    putStr(b, "size");
    put32(b, 3);
    put32(b, 2);
    put32(b, 1);
    put32(b, 2);
    // "structure_world_origin" IntArray [10,64,-20]
    b.push_back(11);
    putStr(b, "structure_world_origin");
    put32(b, 3);
    put32(b, 10);
    put32(b, 64);
    put32(b, static_cast<std::uint32_t>(-20));
    // "structure" compound
    b.push_back(10);
    putStr(b, "structure");
    if(wrapped){
        b.push_back(10);
        putStr(b, "block_indices");
    }
    b.push_back(9); // TAG_List of layers
    putStr(b,wrapped?"data":"block_indices");
    b.push_back(intArray?11:9); // Bedrock v2 uses int arrays, v1 uses lists of ints.
    put32(b,secondLayer?2:1);
    if(!intArray)b.push_back(3);
    put32(b,4);
    for(int n:{0,1,0,0})put32(b,n);
    if(secondLayer){
        if(!intArray)b.push_back(3);
        put32(b,4);
        for(int n=0;n<4;++n)put32(b,static_cast<std::uint32_t>(-1));
    }
    if(wrapped)b.push_back(0);
    // structure.palette compound
    b.push_back(10);
    putStr(b, "palette");
    b.push_back(10);
    putStr(b, "default");
    b.push_back(9); // block_palette: list of compounds
    putStr(b, "block_palette");
    b.push_back(10); // element type compound
    put32(b, 2);
    for (const char *name : {"minecraft:stone", "minecraft:air"}) {
        b.push_back(8);
        putStr(b, "name");
        putStr(b, name);
        b.push_back(0); // end entry
    }
    b.push_back(0); // end default
    b.push_back(0); // end palette
    b.push_back(0); // end structure
    b.push_back(0); // end root
    return b;
}

static void testStructureFiles(){
    namespace fs=std::filesystem;
    using levibatone::bot::readStructureFile;
    const auto root=fs::temp_directory_path()/("levi-structure-"+std::to_string(
         std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {fs::path root;~Cleanup(){std::error_code ec;fs::remove_all(root,ec);}} cleanup{root};
    assert(fs::create_directories(root/"nested"));
    const auto file=root/"nested"/"example.mcstructure";
    {std::ofstream stream(file,std::ios::binary);stream<<"test";assert(stream);}
    std::string error;
    std::vector<std::uint8_t> bytes;
    assert(readStructureFile(root,"nested/example.mcstructure",bytes,error,4)&&bytes.size()==4);
    assert(!readStructureFile(root,"nested/example.mcstructure",bytes,error,3)&&bytes.empty());
    assert(!readStructureFile(root,file,bytes,error)&&bytes.empty());
    assert(!readStructureFile(root,"nested",bytes,error));
    assert(!readStructureFile(root,"missing.mcstructure",bytes,error));
}

int main() {
    testStructureFiles();
    Value nullRoot;
    assert(!parseMcstructure(nullptr, 100, nullRoot));
    const auto bytes = makeStructure();
    Value root;
    assert(parseMcstructure(bytes.data(), bytes.size(), root));
    assert(root.isCompound());
    assert(root.child("structure") && root.child("structure")->child("palette"));
    assert(!root.child("missing") && !root.child("size")->child("missing"));

    int cells=0;
    assert(decodeStructure(root,[&](int x,int y,int z,const std::string& id){
        if(id=="minecraft:air")assert(x==1 && y==0 && z==0);
        ++cells;
    }));
    assert(cells==4);
    Value standard=root;
    auto& structureTags=std::get<Compound>(std::get<Compound>(standard.data).at("structure").data);
    auto& indices=structureTags.at("block_indices");
    Value layersCopy=*indices.child("data");
    indices=std::move(layersCopy);
    cells=0;
    assert(decodeStructure(standard,[&](int x,int y,int z,const std::string& id){
        if(id=="minecraft:air")assert(x==0 && y==0 && z==1);
        ++cells;
    }));
    assert(cells==4);
    structureTags.erase("palette");
    auto unexpected=[](int,int,int,const std::string&){assert(false);};
    assert(!decodeStructure(standard,unexpected));
    for(bool intArray:{false,true}){
        const auto vanilla=makeStructure(false,intArray,!intArray);
        Value versioned;
        assert(parseMcstructure(vanilla.data(),vanilla.size(),versioned));
        int seen=0;
        assert(decodeStructure(versioned,[&](int x,int y,int z,const std::string& id){
            if(id=="minecraft:air")assert(x==0&&y==0&&z==1);
            ++seen;
        }));
        assert(seen==4);
    }
    auto mutate=[&](bool extra,std::int32_t index){
        Value invalid=root;
        auto& obj=std::get<Compound>(invalid.data);
        auto& structure=std::get<Compound>(obj.at("structure").data);
        auto& indices=std::get<Compound>(structure.at("block_indices").data);
        auto& layers=std::get<List>(indices.at("data").data);
        std::get<List>(layers[extra?1:0].data)[3].data=index;
        return invalid;
    };
    assert(!decodeStructure(mutate(false,3),unexpected));
    assert(!decodeStructure(mutate(false,-2),unexpected));
    assert(!decodeStructure(mutate(true,3),unexpected));
    int sparse=0;
    assert(decodeStructure(mutate(false,-1),[&](int,int,int,const std::string&){++sparse;}));
    assert(sparse==3);

    Value bad=root;
    std::get<Compound>(bad.data).at("size").data=List(3,Value{std::int32_t{2147483647}});
    assert(!decodeStructure(bad,unexpected));

    const Compound *obj = root.asCompound();
    assert(obj->count("size") == 1);
    const List *size = obj->at("size").asList();
    assert(size && size->size() == 3);
    assert((*size)[0].asInt() == 2 && (*size)[1].asInt() == 1 && (*size)[2].asInt() == 2);

    const Compound *structure = obj->at("structure").asCompound();
    assert(structure);
    const List *layers = structure->at("block_indices").asCompound()->at("data").asList();
    assert(layers && layers->size() == 2);
    const List *layer0 = (*layers)[0].asList();
    assert(layer0 && layer0->size() == 4);
    assert((*layer0)[1].asInt() == 1);

    const List *palette =
        structure->at("palette").asCompound()->at("default").asCompound()->at("block_palette").asList();
    assert(palette && palette->size() == 2);
    const std::string *stoneName = (*palette)[0].asCompound()->at("name").asString();
    assert(stoneName && *stoneName == "minecraft:stone");

    // Decode like Bot::loadBuild does: [y][z][x], x fastest.
    const int sx = 2, sz = 2;
    for (std::size_t i = 0; i < layer0->size(); ++i) {
        const int x = static_cast<int>(i % sx);
        const int z = static_cast<int>((i / sx) % sz);
        const int y = static_cast<int>(i / (sx * sz));
        assert(x >= 0 && x < sx && z >= 0 && z < sz && y >= 0);
    }
    assert((*layer0)[3].asInt() == 0);

    // Truncated input must fail, not crash.
    Value broken;
    broken=root;
    assert(!parseMcstructure(bytes.data(), bytes.size() / 2, broken));
    assert(!broken.isCompound());
    // The same ordinary structure works at a sufficient value budget but
    // reaches the limit when its nested regions and arrays share a smaller one.
    Reader constrained(bytes.data(),bytes.size(),12);
    assert(!constrained.readRoot(broken) && !broken.isCompound());
    Reader sufficient(bytes.data(),bytes.size(),80);
    assert(sufficient.readRoot(broken) && broken.isCompound());
    std::vector<std::uint8_t> duplicate{10};
    putStr(duplicate,"");
    for(int n:{1,2}){duplicate.push_back(3);putStr(duplicate,"size");put32(duplicate,n);}
    duplicate.push_back(0);
    assert(!parseMcstructure(duplicate.data(),duplicate.size(),broken));
    assert(!broken.isCompound());

    std::printf("nbt self-check passed\n");
    return 0;
}
