#pragma once
#include "bulletdb.hpp"
namespace bullet {
struct Request {
    EngineMode engine;
    uint64_t generation, position;
    bool current(EngineMode active,uint64_t epoch,uint64_t ticket) const {
        return engine==active && generation==epoch && position==ticket;
    }
};
inline EngineMode resolve(bool db,bool maia,bool ready){
    return db && ready ? EngineMode::BulletDB : maia ? EngineMode::Maia : EngineMode::Stockfish;
}
inline bool allowPaint(EngineMode active,bool tagged,bool fresh){
    return active==EngineMode::BulletDB ? tagged&&fresh : !tagged;
}
}
