#pragma once
#include <string>
#include <vector>

namespace BuffCatalog {
    struct Buff {
        int Id = 0;
        std::wstring Name;
    };

    bool Load();
    const std::vector<Buff>& All();
    const Buff* Find(int Id);
}
