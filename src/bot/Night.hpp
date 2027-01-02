#pragma once
#include <cstdint>
#include <optional>

namespace levibatone::bot {

// Is it night in the Overworld? Read from the game where that works. Where it does not,
// zombies and skeletons under the open sky tell, as the sun would burn them: once they
// were there for some seconds it is dark for eight minutes at the most.
class Night {
public:
    static constexpr int kLooks=8;               // a glimpse of one that came out of a cave by day is no night
    static constexpr int kLength=9800,kGap=6000; // ticks; longer than that without one of them, and it is another night
    // Once in a while, in the Overworld. True when it has changed.
    bool look(std::optional<int> missing,bool undeadOutside,std::uint64_t now){
        const bool before=mDark;
        if(missing&&*missing>0&&!mDoubted)mLive=true; // A field that is never written stays at nothing.
        if(undeadOutside){if(!mSeen||now-mLast>std::uint64_t(kGap)){mFirst=now;mLooks=0;}mSeen=true;mLast=now;++mLooks;}
        if(mLive&&missing){if(*missing>=8)mDark=true;else if(*missing<=5)mDark=false;} // In a thunderstorm by day it is 5.
        else mDark=mLooks>=kLooks&&now-mFirst<std::uint64_t(kLength);
        return mDark!=before;
    }
    bool dark()const{return mDark;}
    // Only where that is known: then there is no use looking for what comes out at night.
    bool day(std::uint64_t now)const{
        if(mLive)return !mDark;
        return mLooks>=kLooks&&!mDark&&now-mFirst<std::uint64_t(24000); // The night after the one that was seen begins no later.
    }
    bool read()const{return mLive;}
    // Longer than any night: what was taken for a reading is none.
    void doubt(){mDoubted=true;mLive=mSeen=mDark=false;mLooks=0;}
private:
    bool mLive=false,mDark=false,mSeen=false,mDoubted=false;
    int mLooks=0;
    std::uint64_t mFirst=0,mLast=0;
};

}
