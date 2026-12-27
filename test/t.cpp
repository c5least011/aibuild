#include "../src/core.hpp"
#include <cassert>
#include <iostream>
int main() {
    auto o = core::parse("1,5,2,15,3,45;");
    assert(core::num(o, 2) == 15 && core::num(o, 32, 1) == 1);
    auto v = core::read("```\n211,30,0,0,1,0,2\r\nrac\n1,2,3\n211,9999,0,0,1,0,0\n5,nan,0,0,1,0,0\n```", 90, 30, 10);
    assert(v.size() == 1 && v[0].id == 211);
    assert(core::build(v, 100, 10) == "1,211,2,130,3,10,6,0,32,1,25,2,20,4;");
    assert(core::score("hell lava\n300 90\n", "Hell", 300, 90) > core::score("ice\n300 90\n", "hell", 300, 90));
    std::cout << "ok\n";
}
