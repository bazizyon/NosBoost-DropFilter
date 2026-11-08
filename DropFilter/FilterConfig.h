#pragma once
#include <optional>
#include <string>
#include <vector>

namespace FilterConfig {
    enum class Mode {
        Blacklist,
        Whitelist,
    };

    struct Rule {
        int Buff = 0;
        int Minutes = 0;
        int OrBuff = 0;
        bool Active() const { return Buff > 0 || OrBuff > 0; }
        bool operator==(const Rule&) const = default;
    };

    struct Entry {
        int Vnum = 0;
        std::wstring Name;
        Rule ShowWhen;
    };

    struct Config {
        Mode ListMode = Mode::Blacklist;
        std::vector<Entry> Entries;
    };

    struct State {
        bool Enabled = true;
        std::wstring ActiveConfig;
        Config Current;
    };

    std::vector<std::wstring> List();
    bool IsValidName(const std::wstring& Name);
    bool Save(const std::wstring& Name, const Config& Config);
    std::optional<Config> Load(const std::wstring& Name);

    void SetCharacter(const std::wstring& Name);
    bool HasCharacterState();
    void SaveState(const State& State);
    State LoadState();

    std::wstring RememberedCharacter();
    void RememberCharacter(const std::wstring& Name);
}
