#include <m6502.hpp>

#include <cstdio>

struct Bus {
    std::uint8_t read(std::uint16_t, mos65xx::Access) { return 0xEA; }
    void write(std::uint16_t, std::uint8_t, mos65xx::Access) {}
};

int main() {
    Bus bus;
    mos65xx::Cpu<Bus> cpu(bus);
    std::puts("consumer_cpp ok");
    return 0;
}
