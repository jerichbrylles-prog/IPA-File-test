#include "../ChessAssistantPro/CAPArrowRoute.hpp"
#include <cassert>
#include <cstdio>
int main() {
    using namespace bullet;
    for (bool db : {false, true})
        for (bool ready : {false, true}) {
            assert(resolve(db, false, ready) == EngineMode::Stockfish);
            assert(resolve(db, true, ready) ==
                   ((db && ready) ? EngineMode::BulletDB : EngineMode::Maia));
        }
    std::puts("8 prediction bridge routing cases passed");
}
