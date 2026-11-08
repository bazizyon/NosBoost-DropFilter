#define NOMINMAX
#include <windows.h>

#include "BuffCatalog.h"
#include "ItemCatalog.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace BuffCatalog {
    namespace {
        constexpr char Digits[] = {0x00, 0x20, 0x2D, 0x2E, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x0A, 0x00};
        constexpr size_t LanguageProbe = 400;

        std::vector<Buff> Buffs;
        std::unordered_map<int, size_t> ById;

        std::string DecryptDat(const std::string& Data) {
            std::string Result;
            size_t i = 0;
            while (i < Data.size()) {
                const auto Control = static_cast<uint8_t>(Data[i++]);
                if (Control == 0xFF) {
                    Result += '\r';
                    continue;
                }
                int Count = Control & 0x7F;
                if (Control & 0x80) {
                    while (Count > 0 && i < Data.size()) {
                        const auto Byte = static_cast<uint8_t>(Data[i++]);
                        Result += Digits[Byte >> 4];
                        if (--Count == 0) break;
                        Result += Digits[Byte & 0x0F];
                        Count--;
                    }
                } else {
                    for (; Count > 0 && i < Data.size(); Count--) Result += static_cast<char>(Data[i++] ^ 0x33);
                }
            }
            return Result;
        }

        std::string DataFolder() {
            char Path[MAX_PATH];
            GetModuleFileNameA(nullptr, Path, MAX_PATH);
            const std::string Exe(Path);
            return Exe.substr(0, Exe.find_last_of("\\/") + 1) + "NostaleData\\";
        }

        std::string ReadNosFile(const std::string& Archive, const std::string& Wanted) {
            std::ifstream File(DataFolder() + Archive, std::ios::binary);
            int32_t Files = 0;
            File.read(reinterpret_cast<char*>(&Files), 4);
            for (int i = 0; i < Files && File; i++) {
                int32_t Header[2]{};
                File.read(reinterpret_cast<char*>(Header), 8);
                std::string Name(static_cast<size_t>(std::max(0, Header[1])), '\0');
                File.read(Name.data(), static_cast<std::streamsize>(Name.size()));
                int32_t Info[2]{};
                File.read(reinterpret_cast<char*>(Info), 8);
                if (Name != Wanted) {
                    File.seekg(Info[1], std::ios::cur);
                    continue;
                }
                std::string Data(static_cast<size_t>(std::max(0, Info[1])), '\0');
                File.read(Data.data(), static_cast<std::streamsize>(Data.size()));
                return Info[0] ? DecryptDat(Data) : Data;
            }
            return {};
        }

        std::vector<std::string> SplitLines(const std::string& Text) {
            std::vector<std::string> Lines;
            std::string Line;
            for (const char C : Text) {
                if (C == '\r' || C == '\n') {
                    if (!Line.empty()) Lines.push_back(std::move(Line));
                    Line.clear();
                } else {
                    Line += C;
                }
            }
            if (!Line.empty()) Lines.push_back(std::move(Line));
            return Lines;
        }

        std::vector<std::string> Fields(const std::string& Line) {
            std::vector<std::string> Result;
            size_t Start = 0;
            while (true) {
                const size_t Tab = Line.find('\t', Start);
                Result.push_back(Line.substr(Start, Tab == std::string::npos ? std::string::npos : Tab - Start));
                if (Tab == std::string::npos) return Result;
                Start = Tab + 1;
            }
        }

        std::wstring Widen(const std::string& Text) {
            if (Text.empty()) return {};
            const int Size = MultiByteToWideChar(CP_ACP, 0, Text.c_str(), static_cast<int>(Text.size()), nullptr, 0);
            std::wstring Result(Size, L'\0');
            MultiByteToWideChar(CP_ACP, 0, Text.c_str(), static_cast<int>(Text.size()), Result.data(), Size);
            return Result;
        }

        std::map<std::string, std::string> ReadTexts(const std::string& Language, const std::string& Kind) {
            std::map<std::string, std::string> Texts;
            std::string Lower = Language;
            for (char& C : Lower) C = static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
            for (const std::string& Line : SplitLines(ReadNosFile("NSlangData_" + Language + ".NOS", "_code_" + Lower + "_" + Kind + ".txt"))) {
                const size_t Tab = Line.find('\t');
                if (Tab != std::string::npos) Texts[Line.substr(0, Tab)] = Line.substr(Tab + 1);
            }
            return Texts;
        }

        std::vector<std::string> Languages() {
            std::vector<std::string> Found;
            WIN32_FIND_DATAA Entry{};
            const HANDLE Search = FindFirstFileA((DataFolder() + "NSlangData_*.NOS").c_str(), &Entry);
            if (Search == INVALID_HANDLE_VALUE) return Found;
            do {
                const std::string Name = Entry.cFileName;
                const size_t Start = std::strlen("NSlangData_");
                const size_t Dot = Name.find('.', Start);
                if (Dot != std::string::npos && Dot > Start) Found.push_back(Name.substr(Start, Dot - Start));
            } while (FindNextFileA(Search, &Entry));
            FindClose(Search);
            return Found;
        }

        std::string ClientLanguage() {
            const auto& Items = ItemCatalog::All();
            if (Items.empty()) return {};
            std::string Best;
            size_t BestHits = 0;
            for (const std::string& Language : Languages()) {
                std::unordered_set<std::wstring> Names;
                for (const auto& [Key, Text] : ReadTexts(Language, "Item")) Names.insert(Widen(Text));
                size_t Hits = 0;
                const size_t Step = std::max<size_t>(1, Items.size() / LanguageProbe);
                for (size_t i = 0; i < Items.size(); i += Step) Hits += Names.contains(Items[i].Name);
                if (Hits > BestHits) {
                    BestHits = Hits;
                    Best = Language;
                }
            }
            return Best;
        }
    }

    bool Load() {
        if (!Buffs.empty()) return true;
        const std::string Language = ClientLanguage();
        if (Language.empty()) return false;
        const auto Texts = ReadTexts(Language, "Card");

        std::vector<Buff> Loaded;
        int Id = 0;
        for (const std::string& Line : SplitLines(ReadNosFile("NSgtdData.NOS", "Card.dat"))) {
            const auto Parts = Fields(Line);
            if (Parts.size() < 3) continue;
            if (Parts[1] == "VNUM") Id = std::atoi(Parts[2].c_str());
            if (Parts[1] != "NAME" || Id <= 0) continue;
            const auto Text = Texts.find(Parts[2]);
            if (Text == Texts.end() || Text->second.empty()) continue;
            Loaded.push_back({Id, Widen(Text->second)});
        }
        std::unordered_map<std::wstring, int> Uses;
        for (const Buff& Entry : Loaded) Uses[Entry.Name]++;
        for (Buff& Entry : Loaded) {
            if (Uses[Entry.Name] > 1) Entry.Name += L" (" + std::to_wstring(Entry.Id) + L")";
        }
        std::stable_sort(Loaded.begin(), Loaded.end(), [](const Buff& A, const Buff& B) {
            return _wcsicmp(A.Name.c_str(), B.Name.c_str()) < 0;
        });

        Buffs = std::move(Loaded);
        ById.clear();
        for (size_t i = 0; i < Buffs.size(); i++) ById[Buffs[i].Id] = i;
        return !Buffs.empty();
    }

    const std::vector<Buff>& All() {
        return Buffs;
    }

    const Buff* Find(const int Id) {
        const auto Found = ById.find(Id);
        return Found == ById.end() ? nullptr : &Buffs[Found->second];
    }
}
