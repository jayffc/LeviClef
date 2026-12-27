#pragma once
#include <string>
#include <string_view>
#include <vector>
#include <cstdint>
#include "../bot/SurvivalTasks.hpp"
namespace levibatone::core::v23 {
enum class Move { Unavailable, NoMatch, Sent, Rejected };
struct Slot {std::string collection,item;int index=0,count=0;std::uint64_t observed=0;};
inline bool matches(std::string_view want,std::string_view got){
 if(want=="wood_planks")return bot::v12::woodPlanks(got);
 if(want=="wood_log")return bot::v12::woodLog(got);
 return want==got;
}
inline bool allowed(std::string_view c){return c=="armor_items"||c=="recipe_book"||c=="crafting_output_items"||c=="furnace_output_items"||c=="furnace_ingredient_items"||c=="furnace_fuel_items"||c=="inventory_items"||c=="hotbar_items";}
inline const Slot* find(const std::vector<Slot>& slots,std::string_view collection,std::string_view item,std::uint64_t now){
 for(auto& s:slots)if(s.collection==collection&&s.index>=0&&s.count>0&&now>=s.observed&&now-s.observed<=1500&&matches(item,s.item))return &s;
 return nullptr;
}
// Opt-in ABI experiment. Do not retain stack pointers or enumerate guessed slots.
bool enable();
void disable(); // leaves hooks installed until normal mod unload; no native actions
void uninstall();
void watch(bool on);
std::string status();
std::string outputStatus();
std::vector<std::string> worn(); // read by the last look into armor_items
bool furnaceReady(); // recent native furnace getter, not a generic menu flag
Move inspect(std::string_view collection,std::string_view item,int& count);
Move quickMove(std::string_view collection,std::string_view item,int amount);
}
