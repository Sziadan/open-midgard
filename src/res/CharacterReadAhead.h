#pragma once
#include "core/AssetReadAhead.h"
#include "res/Res.h"
#include <initializer_list>

// Stage cold layers together while the main thread loads the action data.
// Never retain a resource pointer across a frame or a character change.
class CharacterReadAhead {
public:
    CharacterReadAhead(std::initializer_list<const std::string*> layers) {
        for (const auto* path : layers) {
            if (!path->empty() && !g_resMgr.IsLoaded(path->c_str())) batch.request(*path);
        }
    }
private:
    AssetReadAhead batch;
};
