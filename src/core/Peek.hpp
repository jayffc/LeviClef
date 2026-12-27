#pragma once
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <sys/uio.h>
#include <unistd.h>

namespace levibatone::core {

// Reads the memory of this process through the kernel, which reports a bad
// address instead of crashing.
class Peek {
public:
    static bool direct(std::uintptr_t at, void *out, std::size_t bytes) {
        iovec local{out,bytes}, remote{reinterpret_cast<void*>(at),bytes};
        return process_vm_readv(getpid(),&local,1,&remote,1,0)==static_cast<ssize_t>(bytes);
    }
    // For a phone that refuses that: writing it to a pipe checks the address as well.
    static bool piped(std::uintptr_t at, void *out, std::size_t bytes) {
        struct Ends { int fd[2]{-1,-1}; Ends() { if (pipe2(fd,O_CLOEXEC|O_NONBLOCK)) fd[0]=fd[1]=-1; } };
        static const Ends ends;
        if (ends.fd[0]<0) return false;
        for (std::size_t done=0; done<bytes;) {
            const std::size_t piece=std::min<std::size_t>(bytes-done,4096);
            const auto sent=write(ends.fd[1],reinterpret_cast<const void*>(at+done),piece);
            if (sent<=0) return false;
            for (ssize_t got=0; got<sent;) {
                const auto n=read(ends.fd[0],static_cast<char*>(out)+done+got,static_cast<std::size_t>(sent-got));
                if (n<=0) return false;
                got+=n;
            }
            if (static_cast<std::size_t>(sent)!=piece) return false;
            done+=piece;
        }
        return true;
    }
    bool operator()(std::uintptr_t at, void *out, std::size_t bytes) const {
        at&=(std::uintptr_t(1)<<56)-1; // Android marks what is on the heap in the top byte.
        return at && (works() ? direct(at,out,bytes) : piped(at,out,bytes));
    }
    // Tried once on something that is there for sure.
    static bool works() {
        static const bool result=[] {
            const auto sample=std::make_unique<std::uint64_t>(0x5ca1ab1e0ddba11ull); std::uint64_t seen=0;
            return direct(reinterpret_cast<std::uintptr_t>(sample.get())&((std::uintptr_t(1)<<56)-1),&seen,sizeof seen)&&seen==*sample;
        }();
        return result;
    }
};

}
