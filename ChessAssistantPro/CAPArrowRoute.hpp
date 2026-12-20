#pragma once
#include "bulletdb.hpp"
namespace bullet {
// The host must request a prediction before we can supply a database move.
inline EngineMode resolve(bool db, bool hostPrediction, bool bridgeReady) {
    if (!hostPrediction) return EngineMode::Stockfish;
    return db && bridgeReady ? EngineMode::BulletDB : EngineMode::Maia;
}
}
