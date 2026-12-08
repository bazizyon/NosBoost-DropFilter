#define NOMINMAX
#include "TNTCItemDataList.h"
#include "TNTHintWidget.h"
#include <windows.h>

#include "ModContract.h"
#include "ModPinsClient.h"
#include "WidgetKit.h"
#include "TLBSWidget.h"
#include "TEWLabel.h"
#include "TEWEditWidget.h"
#include "TEWButtonWidget.h"
#include "TEWCustomPanelWidget.h"
#include "TEWGraphicButtonWidget.h"
#include "TNTIconWidget.h"
#include "DropPacket.h"
#include "InPacket.h"
#include "OutPacket.h"
#include "GetPacket.h"
#include "ThrowPacket.h"
#include "CMapPacket.h"
#include "CInfoPacket.h"
#include "BfPacket.h"
#include "FilterConfig.h"
#include "ItemCatalog.h"
#include "BuffCatalog.h"
#include "GameHint.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
    constexpr ModClassRequirement Requirements[] = {
        {TLBSWidget::ClassName, TLBSWidget::Version, TLBSWidget::ExpectedSize},
        {TEWCustomPanelWidget::ClassName, TEWCustomPanelWidget::Version, TEWCustomPanelWidget::ExpectedSize},
        {TEWGraphicButtonWidget::ClassName, TEWGraphicButtonWidget::Version, TEWGraphicButtonWidget::ExpectedSize},
        {TEWButtonWidget::ClassName, TEWButtonWidget::Version, TEWButtonWidget::ExpectedSize},
        {TEWEditWidget::ClassName, TEWEditWidget::Version, TEWEditWidget::ExpectedSize},
        {TEWLabel::ClassName, TEWLabel::Version, TEWLabel::ExpectedSize},
        {TNTIconWidget::ClassName, TNTIconWidget::Version, TNTIconWidget::ExpectedSize},
        {TNTCItemDataList::ClassName, TNTCItemDataList::Version, TNTCItemDataList::ExpectedSize},
        {TNTHintWidget::ClassName, TNTHintWidget::Version, TNTHintWidget::ExpectedSize},
    };

    constexpr uint16_t WindowWidth = 300;
    constexpr uint16_t WindowHeight = 480;
    constexpr int16_t Pad = 14;
    constexpr int16_t ContentWidth = WindowWidth - 2 * Pad;
    constexpr int16_t TextNudge = -1;
    constexpr int16_t OptionsTop = 42;
    constexpr int16_t HintTop = 64;
    constexpr int16_t LoadTop = 88;
    constexpr int16_t SaveTop = 112;
    constexpr int16_t PickerTop = 164;
    constexpr int16_t ListTop = 190;
    constexpr int16_t RowHeight = 22;
    constexpr int VisibleRows = 10;
    constexpr int16_t PagerTop = ListTop + VisibleRows * RowHeight + 2;
    constexpr int16_t StatusTop = PagerTop + 24;
    constexpr int16_t IconSize = 18;
    constexpr int16_t RemoveSize = 20;
    constexpr int16_t RemoveX = WindowWidth - Pad - RemoveSize;
    constexpr int16_t RuleWidth = 40;
    constexpr int16_t RuleX = RemoveX - 4 - RuleWidth;
    constexpr int16_t NameX = Pad + IconSize + 6;
    constexpr int16_t NameWidth = RuleX - 4 - NameX;
    constexpr int16_t PageTop = 140;
    constexpr int16_t PageBottom = StatusTop - 2;
    constexpr int16_t RuleFieldX = 80;
    constexpr int16_t RuleBuffTop = 171;
    constexpr int16_t RuleMinutesTop = 198;
    constexpr int16_t RuleOrTop = 231;
    constexpr int16_t RuleInfoTop = 267;
    constexpr int16_t RuleButtonsTop = 406;
    constexpr int16_t HelpWidth = 22;
    constexpr int InfoLines = 3;
    constexpr uint64_t RuleInfoMs = 250;

    const Color PlainColor(255, 255, 255, 255);
    const Color HintColor(255, 190, 190, 190);
    const Color RenamedColor(255, 255, 110, 90);
    const Color MissingColor(255, 150, 150, 150);
    const Color GoodColor(255, 140, 220, 120);
    const Color RuleColor(255, 255, 215, 110);
    const Color HelpColor(255, 90, 170, 255);

    const ModHost* CachedHost = nullptr;
    TLBSWidget* AttachedRoot = nullptr;

    FilterConfig::State Settings;

    std::mutex FilterLock;
    bool FilterEnabled = true;
    FilterConfig::Mode FilterMode = FilterConfig::Mode::Blacklist;
    std::unordered_set<int> FilterVnums;
    std::unordered_set<int> MapObjects;
    std::unordered_set<long> HiddenDrops;
    std::unordered_set<long> DroppedItems;
    constexpr uint64_t OwnDropMs = 3000;
    std::atomic<uint64_t> PutAt{0};
    std::unordered_set<long> OwnDrops;
    std::atomic<int> HiddenCount{0};

    enum class EntryState { Ok, Renamed, Missing };

    struct ListRow {
        TNTIconWidget* Icon = nullptr;
        TEWLabel* Name = nullptr;
        TEWButtonWidget* Rule = nullptr;
        bool RuleShown = false;
        TEWGraphicButtonWidget* Remove = nullptr;
        int Slot = 0;
    };

    struct Help {
        TEWLabel* Mark = nullptr;
        TEWGraphicButtonWidget* Hit = nullptr;
        std::vector<std::wstring> Lines;
    };

    TLBSWidget* ListPage = nullptr;
    TLBSWidget* RulePage = nullptr;
    int RuleVnum = 0;
    TNTIconWidget* RuleIcon = nullptr;
    TEWLabel* RuleTitle = nullptr;
    WidgetKit::Dropdown* BuffPicker = nullptr;
    WidgetKit::Dropdown* OrPicker = nullptr;
    WidgetKit::EditBox MinutesBox{};
    std::wstring MinutesText;
    TEWLabel* InfoLabels[InfoLines] = {};
    std::wstring InfoTexts[InfoLines];
    uint64_t InfoAt = 0;
    Help BuffHelp, MinutesHelp, OrHelp;
    std::vector<int> PickerBuffs;
    bool BuffsReady = false;
    bool HintShown = false;

    TEWCustomPanelWidget* Window = nullptr;
    bool EnabledValue = true;
    TLBSWidget* EnabledBox = nullptr;
    WidgetKit::Dropdown* ModePicker = nullptr;
    TEWLabel* ModeHint = nullptr;
    WidgetKit::Dropdown* ConfigPicker = nullptr;
    WidgetKit::EditBox NameBox{};
    WidgetKit::Dropdown* ItemPicker = nullptr;
    ListRow Rows[VisibleRows];
    TEWLabel* EmptyHint = nullptr;
    TEWGraphicButtonWidget* PrevPage = nullptr;
    TEWGraphicButtonWidget* NextPage = nullptr;
    TEWLabel* PageLabel = nullptr;
    TEWLabel* StatusLines[2] = {};
    TEWLabel* HiddenLabel = nullptr;
    int ShownHidden = -1;
    int ListScroll = 0;
    bool PendingToggle = false;
    bool CatalogReady = false;
    std::atomic<bool> CatalogTried = false;
    std::vector<int> PickerVnums;
    std::vector<std::wstring> ConfigNames;

    struct RuledDrop {
        int Vnum = 0;
        std::string Packet;
        bool Visible = false;
    };

    std::unordered_map<int, FilterConfig::Rule> Rules;
    std::unordered_map<long, RuledDrop> RuledDrops;
    std::unordered_map<int, uint64_t> BuffEnds;
    std::atomic<long> OwnId{0};
    thread_local std::string LastReceived;
    constexpr uint64_t RuleCheckMs = 250;
    uint64_t RuleCheckedAt = 0;

    bool BuffOn(const int Card, const uint64_t Now, uint64_t* Left = nullptr) {
        const auto Found = BuffEnds.find(Card);
        if (Found == BuffEnds.end() || Found->second <= Now) return false;
        if (Left) *Left = Found->second - Now;
        return true;
    }

    bool RuleShows(const FilterConfig::Rule& Rule, const uint64_t Now) {
        if (Rule.OrBuff > 0 && BuffOn(Rule.OrBuff, Now)) return true;
        if (Rule.Buff <= 0) return false;
        uint64_t Left = 0;
        if (!BuffOn(Rule.Buff, Now, &Left)) return true;
        return Left < static_cast<uint64_t>(Rule.Minutes) * 60000;
    }

    bool HiddenByList(const int Vnum) {
        if (!FilterEnabled) return false;
        const bool Listed = FilterVnums.contains(Vnum);
        return FilterMode == FilterConfig::Mode::Blacklist ? Listed : !Listed;
    }

    void RebuildFilter() {
        std::lock_guard Lock(FilterLock);
        FilterEnabled = Settings.Enabled;
        FilterMode = Settings.Current.ListMode;
        FilterVnums.clear();
        Rules.clear();
        for (const auto& Entry : Settings.Current.Entries) {
            FilterVnums.insert(Entry.Vnum);
            if (Entry.ShowWhen.Active()) Rules[Entry.Vnum] = Entry.ShowWhen;
        }
        RuleCheckedAt = 0;
    }

    bool HideAndRemember(const int Vnum, const long DropId, const bool Dropped, const char* Header) {
        std::lock_guard Lock(FilterLock);
        if (Dropped) DroppedItems.insert(DropId);
        if (!FilterEnabled || OwnDrops.contains(DropId)) return false;
        const bool Listed = FilterVnums.contains(Vnum);
        if (!Listed && MapObjects.contains(Vnum) && !DroppedItems.contains(DropId)) return false;
        if (const auto Rule = Rules.find(Vnum); Listed && Rule != Rules.end()) {
            const bool Show = RuleShows(Rule->second, GetTickCount64());
            const bool Ours = LastReceived.compare(0, std::strlen(Header), Header) == 0;
            RuledDrops[DropId] = {Vnum, Ours ? LastReceived : std::string(), Show};
            if (!Show) HiddenDrops.insert(DropId);
            return !Show;
        }
        const bool Hide = FilterMode == FilterConfig::Mode::Blacklist ? Listed : !Listed;
        if (Hide) HiddenDrops.insert(DropId);
        return Hide;
    }

    std::vector<std::string> RecheckRules() {
        std::vector<std::string> Packets;
        const uint64_t Now = GetTickCount64();
        std::lock_guard Lock(FilterLock);
        if (Now - RuleCheckedAt < RuleCheckMs) return Packets;
        RuleCheckedAt = Now;
        for (auto& [DropId, Drop] : RuledDrops) {
            const auto Rule = Rules.find(Drop.Vnum);
            const bool Show = !FilterEnabled
                              || (Rule != Rules.end() ? RuleShows(Rule->second, Now) : !HiddenByList(Drop.Vnum));
            if (Show == Drop.Visible || (Show && Drop.Packet.empty())) continue;
            Drop.Visible = Show;
            if (Show) {
                Packets.push_back(Drop.Packet);
                HiddenDrops.erase(DropId);
                --HiddenCount;
            } else {
                Packets.push_back("out 9 " + std::to_string(DropId));
                HiddenDrops.insert(DropId);
                ++HiddenCount;
            }
        }
        return Packets;
    }

    void __cdecl OnRawPacket(const char* Packet, const bool IsSend) {
        if (IsSend) {
            if (std::strncmp(Packet, "put ", 4) == 0) PutAt = GetTickCount64();
            return;
        }
        if (std::strncmp(Packet, "drop ", 5) == 0 || std::strncmp(Packet, "throw ", 6) == 0
            || std::strncmp(Packet, "in 9 ", 5) == 0) {
            LastReceived = Packet;
        }
    }

    bool OnDrop(const Packet::DropPacket& Packet) {
        if (Packet.ownerID <= 0 && PutAt && GetTickCount64() - PutAt < OwnDropMs) {
            PutAt = 0;
            std::lock_guard Lock(FilterLock);
            OwnDrops.insert(Packet.dropID);
            DroppedItems.insert(Packet.dropID);
            return true;
        }
        if (!HideAndRemember(Packet.itemVNum, Packet.dropID, true, "drop ")) return true;
        ++HiddenCount;
        return false;
    }

    bool OnThrow(const Packet::ThrowPacket& Packet) {
        if (!HideAndRemember(Packet.itemVNum, Packet.dropID, true, "throw ")) return true;
        ++HiddenCount;
        return false;
    }

    bool OnIn(const Packet::InPacket& Packet) {
        if (Packet.entityType != EntityType::Object) return true;
        if (!HideAndRemember(Packet.entityVNum, Packet.entityID, false, "in 9 ")) return true;
        ++HiddenCount;
        return false;
    }

    bool OnOut(const Packet::OutPacket& Packet) {
        if (Packet.entityType != EntityType::Object) return true;
        std::lock_guard Lock(FilterLock);
        RuledDrops.erase(Packet.entityID);
        return HiddenDrops.erase(Packet.entityID) == 0;
    }

    bool OnPickUp(const Packet::GetPacket& Packet) {
        std::lock_guard Lock(FilterLock);
        DroppedItems.erase(Packet.dropID);
        OwnDrops.erase(Packet.dropID);
        RuledDrops.erase(Packet.dropID);
        return HiddenDrops.erase(Packet.dropID) == 0;
    }

    bool OnBuff(const Packet::BfPacket& Packet) {
        if (Packet.entityType != EntityType::Player || Packet.entityID != OwnId) return true;
        std::lock_guard Lock(FilterLock);
        if (Packet.duration > 0) {
            BuffEnds[Packet.cardID] = GetTickCount64() + static_cast<uint64_t>(Packet.duration) * 100;
        } else {
            BuffEnds.erase(Packet.cardID);
        }
        RuleCheckedAt = 0;
        return true;
    }

    std::mutex CharacterLock;
    std::wstring ArrivedCharacter;

    bool OnCharacter(const Packet::CInfoPacket& P) {
        const int Size = MultiByteToWideChar(CP_ACP, 0, P.name.c_str(), static_cast<int>(P.name.size()), nullptr, 0);
        std::wstring Name(Size, L'\0');
        MultiByteToWideChar(CP_ACP, 0, P.name.c_str(), static_cast<int>(P.name.size()), Name.data(), Size);
        if (OwnId != P.characterID) {
            OwnId = P.characterID;
            std::lock_guard Lock(FilterLock);
            BuffEnds.clear();
        }
        std::lock_guard Lock(CharacterLock);
        ArrivedCharacter = Name;
        return true;
    }

    bool OnMapChange(const Packet::CMapPacket&) {
        std::lock_guard Lock(FilterLock);
        HiddenDrops.clear();
        DroppedItems.clear();
        OwnDrops.clear();
        RuledDrops.clear();
        HiddenCount = 0;
        CatalogTried = false;
        return true;
    }

    void Attach(TLBSWidget* Parent, TLBSWidget* Child) {
        if (!Parent || !Child) return;
        Child->parent = Parent;
        Parent->childrenList->push_back(Child);
    }

    void Show(TLBSWidget* Widget, const bool Visible) {
        if (Widget && Widget->isVisible != Visible) Widget->isVisible = Visible;
    }

    void Place(TLBSWidget* Widget, const int16_t X, const int16_t Y, const int16_t Width, const int16_t Height) {
        if (Widget) Widget->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
    }

    TEWLabel* AddLabel(TLBSWidget* Parent, const int16_t X, const int16_t TextY, const int16_t Width,
                       const uint8_t Alignment, const wchar_t* Text) {
        TEWLabel* Label = Widget::Create<TEWLabel>(CachedHost);
        if (!Label) return nullptr;
        Place(Label, X, static_cast<int16_t>(TextY + TextNudge), Width, 30);
        Label->textAlignment = Alignment;
        Label->pxPerLine = Width;
        Label->SetText(Text);
        Attach(Parent, Label);
        return Label;
    }

    void SetLabel(TEWLabel* Label, const std::wstring& Text, const Color& TextColor) {
        if (!Label) return;
        Label->SetText(Text.c_str());
        Label->textColor = TextColor;
    }

    std::wstring Fit(const std::wstring& Text, const int Width) {
        if (WidgetKit::MeasureText(1, Text.c_str()) <= Width) return Text;
        std::wstring Cut = Text;
        while (!Cut.empty() && WidgetKit::MeasureText(1, (Cut + L"..").c_str()) > Width) Cut.pop_back();
        return Cut + L"..";
    }

    TEWGraphicButtonWidget* AddSpriteButton(TLBSWidget* Parent, std::initializer_list<AtlasFrame> Frames,
                                            const WidgetKit::ClickFn OnClick, void* Argument) {
        TEWGraphicButtonWidget* Button = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
        if (!Button) return nullptr;
        delete[] Button->imageData.atlasFrames;
        Button->imageData.imageName = 1593835585;
        Button->imageData.imageWidth = 512;
        Button->imageData.imageHeight = 512;
        Button->imageData.frameCount = static_cast<int16_t>(Frames.size());
        Button->imageData.atlasFrames = new AtlasFrame[Frames.size()];
        std::copy(Frames.begin(), Frames.end(), Button->imageData.atlasFrames);
        Button->drawMode = 0;
        WidgetKit::SetOnClick(Button, OnClick, Argument);
        Attach(Parent, Button);
        return Button;
    }

    TEWGraphicButtonWidget* AddBlueButton(TLBSWidget* Parent, const int16_t X, const int16_t Y, const wchar_t* Text,
                                          const WidgetKit::ClickFn OnClick) {
        TEWGraphicButtonWidget* Button = AddSpriteButton(Parent, {
            {419, 308, 5, 24}, {424, 308, 10, 24}, {409, 308, 10, 24},
            {445, 308, 5, 24}, {450, 308, 10, 24}, {435, 308, 10, 24},
            {471, 308, 5, 24}, {476, 308, 10, 24}, {461, 308, 10, 24},
        }, OnClick, nullptr);
        if (!Button) return nullptr;
        constexpr int16_t Cap = 10;
        constexpr int16_t Air = 8;
        const int Measured = WidgetKit::MeasureText(1, Text);
        const auto Width = static_cast<int16_t>(std::max(40, (Measured > 0 ? Measured : 30) + 2 * (Cap + Air)));
        Button->nineSliceInfo = {static_cast<uint16_t>(Width - 2 * Cap), 25, static_cast<uint16_t>(Width - Cap), 25,
                                 Cap, 0, Cap, 0};
        Button->sliceCount = 3;
        Button->drawMode = 4;
        Button->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + 25)};
        TEWLabel* Caption = AddLabel(Button, 0, 6, Width, 3, Text);
        if (Caption) {
            Caption->textColor = Color(255, 201, 227, 252);
            Caption->shadowColor = Color(255, 1, 61, 255);
        }
        return Button;
    }

    void SetStatus(const std::wstring& First, const Color& FirstColor, const std::wstring& Second = L"",
                   const Color& SecondColor = HintColor) {
        SetLabel(StatusLines[0], Fit(First, ContentWidth), FirstColor);
        SetLabel(StatusLines[1], Fit(Second, ContentWidth), SecondColor);
    }

    EntryState StateOf(const FilterConfig::Entry& Entry) {
        if (!CatalogReady) return EntryState::Ok;
        const ItemCatalog::Item* Item = ItemCatalog::Find(Entry.Vnum);
        if (!Item) return EntryState::Missing;
        return Item->Name == Entry.Name ? EntryState::Ok : EntryState::Renamed;
    }

    void SetRuleLook(ListRow& Row, const bool HasRule) {
        if (!Row.Rule || Row.RuleShown == HasRule) return;
        Row.RuleShown = HasRule;
        for (ButtonTextStyle& Style : Row.Rule->styles) Style.textColor = HasRule ? RuleColor : PlainColor;
    }

    TEWButtonWidget* AddGrayButton(TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width,
                                   const wchar_t* Text, const WidgetKit::ClickFn OnClick, void* Argument) {
        auto* Button = Widget::Create<TEWButtonWidget>(CachedHost);
        if (!Button) return nullptr;
        Button->rect = {X, Y, X, Y};
        Button->SetWidth(Width);
        Button->SetCaption(Text);
        const int Measured = std::max(0, WidgetKit::MeasureText(1, Text));
        Button->textX = static_cast<int16_t>(std::max(0, (Width - Measured) / 2));
        Button->textWidth = static_cast<int16_t>(std::min<int>(Width, Measured + 2));
        for (ButtonTextStyle& Style : Button->styles) Style.textColor = PlainColor;
        WidgetKit::SetOnClick(Button, OnClick, Argument);
        Attach(Parent, Button);
        return Button;
    }

    TEWGraphicButtonWidget* AddHitArea(TLBSWidget* Parent, const int16_t X, const int16_t Y, const int16_t Width,
                                       const int16_t Height) {
        auto* Area = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
        if (!Area) return nullptr;
        delete[] Area->imageData.atlasFrames;
        Area->imageData.imageName = 1593835585;
        Area->imageData.frameCount = 3;
        Area->imageData.atlasFrames = new AtlasFrame[3]{{0, 0, 1, 1}, {0, 0, 1, 1}, {0, 0, 1, 1}};
        Area->drawMode = 0;
        Area->color = Color(0, 255, 255, 255);
        Area->rect = {X, Y, static_cast<int16_t>(X + Width), static_cast<int16_t>(Y + Height)};
        Attach(Parent, Area);
        return Area;
    }

    bool Hovered(const TEWGraphicButtonWidget* Area) {
        if (!Area || !Area->hovered) return false;
        for (const TLBSWidget* At = Area; At; At = At->parent) {
            if (!At->isVisible) return false;
        }
        return true;
    }

    Help AddLabelWithHelp(TLBSWidget* Parent, const int16_t X, const int16_t TextY, const wchar_t* Text,
                          std::vector<std::wstring> Lines) {
        const int16_t Width = static_cast<int16_t>(std::max(0, WidgetKit::MeasureText(1, Text)) + 2);
        AddLabel(Parent, X, TextY, Width, 1, Text);
        const auto MarkX = static_cast<int16_t>(X + Width + 3);
        Help Entry;
        Entry.Mark = AddLabel(Parent, MarkX, TextY, HelpWidth, 1, L"(?)");
        if (Entry.Mark) Entry.Mark->textColor = HelpColor;
        Entry.Hit = AddHitArea(Parent, MarkX, static_cast<int16_t>(TextY + TextNudge), HelpWidth, 15);
        Entry.Lines = std::move(Lines);
        return Entry;
    }

    FilterConfig::Entry* RuleEntry() {
        auto& Entries = Settings.Current.Entries;
        const auto Found = std::find_if(Entries.begin(), Entries.end(),
                                        [](const FilterConfig::Entry& Entry) { return Entry.Vnum == RuleVnum; });
        return Found == Entries.end() ? nullptr : &*Found;
    }

    std::wstring BuffName(const int Id) {
        const BuffCatalog::Buff* Buff = BuffCatalog::Find(Id);
        return Buff ? Buff->Name : L"Buff " + std::to_wstring(Id);
    }

    std::wstring Clock(const uint64_t Ms) {
        const uint64_t Seconds = (Ms + 999) / 1000;
        wchar_t Text[32];
        swprintf_s(Text, L"%llu:%02llu", Seconds / 60, Seconds % 60);
        return Text;
    }

    std::vector<std::wstring> RuleSummary(const FilterConfig::Rule& Rule) {
        if (!Rule.Active()) return {L"Rule", L"Show this item only while a buff is missing", L"or running out. Click to set it up."};
        std::vector<std::wstring> Lines{L"Rule"};
        if (Rule.Buff > 0) {
            Lines.push_back(L"Shows while " + BuffName(Rule.Buff) + L" is missing"
                            + (Rule.Minutes > 0 ? L" or has under " + std::to_wstring(Rule.Minutes) + L" min left" : L""));
        }
        if (Rule.OrBuff > 0) Lines.push_back(std::wstring(Rule.Buff > 0 ? L"or" : L"Shows") + L" while " + BuffName(Rule.OrBuff) + L" is on");
        Lines.push_back(L"Hidden the rest of the time.");
        return Lines;
    }

    void RefreshModeHint() {
        const bool Whitelist = Settings.Current.ListMode == FilterConfig::Mode::Whitelist;
        SetLabel(ModeHint, Whitelist ? L"Hides every drop that is not in the list."
                                     : L"Hides the drops that are in the list.", HintColor);
    }

    void RefreshList() {
        const auto& Entries = Settings.Current.Entries;
        const int Total = static_cast<int>(Entries.size());
        ListScroll = std::clamp(ListScroll, 0, std::max(0, Total - VisibleRows));

        for (int i = 0; i < VisibleRows; i++) {
            ListRow& Row = Rows[i];
            const int Index = ListScroll + i;
            const bool Visible = Index < Total;
            Show(Row.Name, Visible);
            Show(Row.Rule, Visible);
            Show(Row.Remove, Visible);
            if (!Visible) {
                WidgetKit::SetItemIcon(Row.Icon, -1);
                continue;
            }
            const FilterConfig::Entry& Entry = Entries[Index];
            SetRuleLook(Row, Entry.ShowWhen.Active());
            const ItemCatalog::Item* Item = ItemCatalog::Find(Entry.Vnum);
            WidgetKit::SetItemIcon(Row.Icon, Item ? Item->Icon : static_cast<int16_t>(-1));
            switch (StateOf(Entry)) {
                case EntryState::Ok:
                    SetLabel(Row.Name, Fit(Item ? Item->Name : Entry.Name, NameWidth), PlainColor);
                    break;
                case EntryState::Renamed:
                    SetLabel(Row.Name, Fit(Item->Name + L" (saved: " + Entry.Name + L")", NameWidth), RenamedColor);
                    break;
                case EntryState::Missing:
                    SetLabel(Row.Name, Fit(Entry.Name + L" (unknown id " + std::to_wstring(Entry.Vnum) + L")", NameWidth),
                             MissingColor);
                    break;
            }
        }

        Show(EmptyHint, Total == 0);
        const bool Paged = Total > VisibleRows;
        Show(PrevPage, Paged && ListScroll > 0);
        Show(NextPage, Paged && ListScroll + VisibleRows < Total);
        Show(PageLabel, Paged);
        if (Paged && PageLabel) {
            PageLabel->SetText((std::to_wstring(ListScroll + 1) + L"-"
                                + std::to_wstring(std::min(Total, ListScroll + VisibleRows)) + L" / "
                                + std::to_wstring(Total)).c_str());
        }
    }

    void Commit() {
        FilterConfig::SaveState(Settings);
        RebuildFilter();
        RefreshList();
    }

    void RefreshConfigs(const std::wstring& Select) {
        ConfigNames = FilterConfig::List();
        if (!ConfigPicker) return;
        ConfigPicker->SetItems(ConfigNames);
        const auto Found = std::find(ConfigNames.begin(), ConfigNames.end(), Select);
        ConfigPicker->SetSelected(Found == ConfigNames.end() ? -1 : static_cast<int>(Found - ConfigNames.begin()));
    }

    void LoadCatalog() {
        CatalogTried = true;
        CatalogReady = ItemCatalog::Load();
        if (!CatalogReady) return;
        std::lock_guard Lock(FilterLock);
        MapObjects.clear();
        for (const auto& Item : ItemCatalog::All()) {
            if (Item.MapObject) MapObjects.insert(Item.Vnum);
        }
    }

    void FillItemPicker() {
        if (!ItemPicker) return;
        LoadCatalog();
        std::vector<std::wstring> Names;
        std::vector<int16_t> Icons;
        PickerVnums.clear();
        for (const auto& Item : ItemCatalog::All()) {
            Names.push_back(Item.Name);
            Icons.push_back(Item.Icon);
            PickerVnums.push_back(Item.Vnum);
        }
        ItemPicker->SetItems(std::move(Names), std::move(Icons));
    }

    void ReportLoaded(const std::wstring& Name) {
        int Renamed = 0, Missing = 0;
        for (const auto& Entry : Settings.Current.Entries) {
            const EntryState State = StateOf(Entry);
            if (State == EntryState::Renamed) Renamed++;
            if (State == EntryState::Missing) Missing++;
        }
        const std::wstring First = L"Loaded '" + Name + L"': " + std::to_wstring(Settings.Current.Entries.size())
                                   + L" items.";
        if (!CatalogReady) {
            SetStatus(First, GoodColor, L"Item list not found, names not checked.", RenamedColor);
        } else if (Renamed || Missing) {
            std::wstring Second = L"Check the red rows:";
            if (Renamed) Second += L" " + std::to_wstring(Renamed) + L" renamed";
            if (Missing) Second += std::wstring(Renamed ? L"," : L"") + L" " + std::to_wstring(Missing) + L" unknown";
            SetStatus(First, GoodColor, Second + L".", RenamedColor);
        } else {
            SetStatus(First, GoodColor, L"Every id still has its saved name.");
        }
    }

    void __cdecl OnEnabledChanged(void*) {
        Settings.Enabled = EnabledValue;
        Commit();
    }

    void __cdecl OnModePicked(void*, const int Index) {
        Settings.Current.ListMode = Index == 1 ? FilterConfig::Mode::Whitelist : FilterConfig::Mode::Blacklist;
        RefreshModeHint();
        Commit();
    }

    void __cdecl OnItemPicked(void*, const int Index) {
        if (ItemPicker) ItemPicker->SetSelected(-1);
        if (Index < 0 || Index >= static_cast<int>(PickerVnums.size())) return;
        const int Vnum = PickerVnums[Index];
        auto& Entries = Settings.Current.Entries;
        const auto Existing = std::find_if(Entries.begin(), Entries.end(),
                                           [&](const FilterConfig::Entry& Entry) { return Entry.Vnum == Vnum; });
        const ItemCatalog::Item* Item = ItemCatalog::Find(Vnum);
        if (Existing != Entries.end()) {
            ListScroll = static_cast<int>(Existing - Entries.begin());
            SetStatus((Item ? Item->Name : std::to_wstring(Vnum)) + L" is already in the list.", HintColor);
            RefreshList();
            return;
        }
        Entries.push_back({Vnum, Item ? Item->Name : L""});
        ListScroll = static_cast<int>(Entries.size()) - VisibleRows;
        Commit();
        SetStatus(L"Added " + (Item ? Item->Name : std::to_wstring(Vnum)) + L".", GoodColor);
    }

    void __cdecl OnRemoveRow(void* Argument) {
        const auto* Row = static_cast<ListRow*>(Argument);
        auto& Entries = Settings.Current.Entries;
        const int Index = ListScroll + Row->Slot;
        if (Index >= static_cast<int>(Entries.size())) return;
        Entries.erase(Entries.begin() + Index);
        Commit();
    }

    void __cdecl OnPrevPage(void*) {
        ListScroll -= VisibleRows;
        RefreshList();
    }

    void __cdecl OnNextPage(void*) {
        ListScroll += VisibleRows;
        RefreshList();
    }

    void ShowRulePage(bool Open);

    void __cdecl OnConfigPicked(void*, const int Index) {
        if (Index < 0 || Index >= static_cast<int>(ConfigNames.size())) return;
        const std::wstring Name = ConfigNames[Index];
        const auto Loaded = FilterConfig::Load(Name);
        if (!Loaded) {
            SetStatus(L"Couldn't read '" + Name + L"'.", RenamedColor);
            return;
        }
        Settings.Current = *Loaded;
        Settings.ActiveConfig = Name;
        if (NameBox.Edit) NameBox.Edit->SetText(Name.c_str());
        if (ModePicker) ModePicker->SetSelected(Settings.Current.ListMode == FilterConfig::Mode::Whitelist ? 1 : 0);
        RefreshModeHint();
        ListScroll = 0;
        ShowRulePage(false);
        Commit();
        ReportLoaded(Name);
    }

    void __cdecl OnSave(void*) {
        const std::wstring Name = NameBox.Edit ? NameBox.Edit->GetText() : L"";
        if (!FilterConfig::IsValidName(Name)) {
            SetStatus(L"Type a name first (no \\ / : * ? \" < > |).", RenamedColor);
            return;
        }
        const bool Existed = std::find(ConfigNames.begin(), ConfigNames.end(), Name) != ConfigNames.end();
        if (!FilterConfig::Save(Name, Settings.Current)) {
            SetStatus(L"Couldn't save '" + Name + L"'.", RenamedColor);
            return;
        }
        Settings.ActiveConfig = Name;
        FilterConfig::SaveState(Settings);
        RefreshConfigs(Name);
        SetStatus((Existed ? L"Saved over '" : L"Saved '") + Name + L"'.", GoodColor);
    }

    int BuffIndex(const int Id) {
        const auto Found = std::find(PickerBuffs.begin(), PickerBuffs.end(), Id);
        return Found == PickerBuffs.end() ? 0 : static_cast<int>(Found - PickerBuffs.begin());
    }

    void FillBuffPickers() {
        if (!BuffsReady) {
            if (!CatalogReady) LoadCatalog();
            BuffsReady = CatalogReady && BuffCatalog::Load();
        }
        std::vector<std::wstring> Names{L"None"};
        PickerBuffs = {0};
        for (const auto& Buff : BuffCatalog::All()) {
            Names.push_back(Buff.Name);
            PickerBuffs.push_back(Buff.Id);
        }
        if (BuffPicker) BuffPicker->SetItems(Names);
        if (OrPicker) OrPicker->SetItems(std::move(Names));
    }

    void SetInfo(const int Line, const std::wstring& Text) {
        if (!InfoLabels[Line] || InfoTexts[Line] == Text) return;
        InfoTexts[Line] = Text;
        SetLabel(InfoLabels[Line], Fit(Text, ContentWidth), HintColor);
    }

    void RefreshRuleInfo() {
        const FilterConfig::Entry* Entry = RuleEntry();
        if (!Entry) return;
        const FilterConfig::Rule Rule = Entry->ShowWhen;
        const uint64_t Now = GetTickCount64();
        uint64_t Left = 0, OrLeft = 0;
        bool On = false, OrOn = false, Shows = false;
        int Ruled = 0;
        {
            std::lock_guard Lock(FilterLock);
            On = Rule.Buff > 0 && BuffOn(Rule.Buff, Now, &Left);
            OrOn = Rule.OrBuff > 0 && BuffOn(Rule.OrBuff, Now, &OrLeft);
            Shows = RuleShows(Rule, Now);
            for (const auto& [Id, Drop] : RuledDrops) Ruled += Drop.Vnum == RuleVnum;
        }
        SetInfo(0, Rule.Buff > 0 ? BuffName(Rule.Buff) + (On ? L": " + Clock(Left) + L" left." : L": not on.") : L"");
        SetInfo(1, Rule.OrBuff > 0 ? BuffName(Rule.OrBuff) + (OrOn ? L": on, " + Clock(OrLeft) + L" left." : L": not on.") : L"");
        std::wstring State;
        if (!Rule.Active()) {
            State = L"No rule: the list decides, like for any item.";
        } else if (Shows) {
            State = L"Shown now.";
        } else if (Rule.Buff > 0 && On && Rule.Minutes > 0) {
            State = L"Hidden now. Shows in " + Clock(Left - static_cast<uint64_t>(Rule.Minutes) * 60000) + L".";
        } else {
            State = L"Hidden now.";
        }
        if (Rule.Active() && Ruled > 0) State += L" " + std::to_wstring(Ruled) + L" on this map.";
        SetInfo(2, State);
    }

    void ShowRulePage(const bool Open) {
        if (!Open) {
            for (WidgetKit::Dropdown* Picker : {BuffPicker, OrPicker}) {
                if (Picker) Picker->SetOpen(false);
            }
        }
        Show(ListPage, !Open);
        Show(RulePage, Open);
    }

    void OpenRule(const int Vnum) {
        RuleVnum = Vnum;
        const FilterConfig::Entry* Entry = RuleEntry();
        if (!Entry) return;
        FillBuffPickers();
        const ItemCatalog::Item* Item = ItemCatalog::Find(Vnum);
        const std::wstring Name = Item ? Item->Name : Entry->Name;
        WidgetKit::SetItemIcon(RuleIcon, Item ? Item->Icon : static_cast<int16_t>(-1));
        SetLabel(RuleTitle, Fit(L"Rule for " + Name, ContentWidth - IconSize - 6), RuleColor);
        if (BuffPicker) BuffPicker->SetSelected(BuffIndex(Entry->ShowWhen.Buff));
        if (OrPicker) OrPicker->SetSelected(BuffIndex(Entry->ShowWhen.OrBuff));
        MinutesText = std::to_wstring(Entry->ShowWhen.Minutes);
        if (MinutesBox.Edit) MinutesBox.Edit->SetText(MinutesText.c_str());
        for (std::wstring& Text : InfoTexts) Text = L"-";
        RefreshRuleInfo();
        if (!BuffsReady) SetStatus(L"Couldn't read the game's buff list.", RenamedColor);
        ShowRulePage(true);
    }

    void SaveRule(const FilterConfig::Rule& Rule) {
        FilterConfig::Entry* Entry = RuleEntry();
        if (!Entry || Entry->ShowWhen == Rule) return;
        Entry->ShowWhen = Rule;
        Commit();
        RefreshRuleInfo();
    }

    void __cdecl OnRuleClicked(void* Argument) {
        const auto* Row = static_cast<ListRow*>(Argument);
        const auto& Entries = Settings.Current.Entries;
        const int Index = ListScroll + Row->Slot;
        if (Index < static_cast<int>(Entries.size())) OpenRule(Entries[Index].Vnum);
    }

    void __cdecl OnBuffPicked(void*, const int Index) {
        const FilterConfig::Entry* Entry = RuleEntry();
        if (!Entry || Index < 0 || Index >= static_cast<int>(PickerBuffs.size())) return;
        FilterConfig::Rule Rule = Entry->ShowWhen;
        Rule.Buff = PickerBuffs[Index];
        SaveRule(Rule);
    }

    void __cdecl OnOrPicked(void*, const int Index) {
        const FilterConfig::Entry* Entry = RuleEntry();
        if (!Entry || Index < 0 || Index >= static_cast<int>(PickerBuffs.size())) return;
        FilterConfig::Rule Rule = Entry->ShowWhen;
        Rule.OrBuff = PickerBuffs[Index];
        SaveRule(Rule);
    }

    void ReadMinutes() {
        if (!MinutesBox.Edit) return;
        const std::wstring Text = MinutesBox.Edit->GetText();
        if (Text == MinutesText) return;
        MinutesText = Text;
        const FilterConfig::Entry* Entry = RuleEntry();
        if (!Entry || Text.empty() || Text.find_first_not_of(L"0123456789") != std::wstring::npos) return;
        FilterConfig::Rule Rule = Entry->ShowWhen;
        Rule.Minutes = std::min(999, std::stoi(Text.substr(0, 4)));
        SaveRule(Rule);
    }

    void __cdecl OnRemoveRule(void*) {
        SaveRule({});
        if (BuffPicker) BuffPicker->SetSelected(0);
        if (OrPicker) OrPicker->SetSelected(0);
        SetStatus(L"Rule removed.", GoodColor);
        ShowRulePage(false);
    }

    void __cdecl OnRuleBack(void*) {
        ShowRulePage(false);
    }

    TLBSWidget* AddPage(TLBSWidget* Parent) {
        TLBSWidget* Page = Widget::Create<TLBSWidget>(CachedHost);
        if (!Page) return nullptr;
        Place(Page, 0, PageTop, WindowWidth, PageBottom - PageTop);
        Attach(Parent, Page);
        return Page;
    }

    constexpr int16_t In(const int16_t Y) {
        return static_cast<int16_t>(Y - PageTop);
    }

    void CreateRulePage() {
        RulePage = AddPage(Window);
        if (!RulePage) return;
        RulePage->isVisible = false;
        RuleIcon = WidgetKit::CreateItemIcon(CachedHost, Pad, In(PickerTop - 20), IconSize, -1);
        Attach(RulePage, RuleIcon);
        RuleTitle = AddLabel(RulePage, NameX, In(PickerTop - 16), ContentWidth - IconSize - 6, 1, L"");
        BuffHelp = AddLabelWithHelp(RulePage, Pad, In(RuleBuffTop + 3), L"Buff",
                                    {L"Buff", L"Shows the item only while this buff is missing,",
                                     L"or has less time left than the minutes below."});
        MinutesHelp = AddLabelWithHelp(RulePage, Pad, In(RuleMinutesTop + 4), L"Under",
                                       {L"Under", L"Minutes left on the buff above. Under this the item",
                                        L"shows up, above it stays hidden. 0 = only when missing."});
        MinutesBox = WidgetKit::CreateEditBox(CachedHost, RuleFieldX, In(RuleMinutesTop), 36, 20);
        Attach(RulePage, MinutesBox.Frame);
        AddLabel(RulePage, RuleFieldX + 42, In(RuleMinutesTop + 4), ContentWidth - (RuleFieldX + 42 - Pad), 1,
                 L"min left, or missing");
        OrHelp = AddLabelWithHelp(RulePage, Pad, In(RuleOrTop + 3), L"Or buff",
                                  {L"Or buff", L"Also shows the item while this buff is on."});
        for (int i = 0; i < InfoLines; i++) {
            InfoLabels[i] = AddLabel(RulePage, Pad, In(static_cast<int16_t>(RuleInfoTop + i * 18)), ContentWidth, 1, L"");
            if (InfoLabels[i]) InfoLabels[i]->textColor = HintColor;
        }
        AddGrayButton(RulePage, Pad, In(RuleButtonsTop + 4), 90, L"Remove rule", &OnRemoveRule, nullptr);
        const int16_t BackWidth = static_cast<int16_t>(std::max(40, WidgetKit::MeasureText(1, L"Back") + 36));
        AddBlueButton(RulePage, static_cast<int16_t>(WindowWidth - Pad - BackWidth), In(RuleButtonsTop), L"Back", &OnRuleBack);

        WidgetKit::Dropdown::Desc OrDesc;
        OrDesc.X = RuleFieldX;
        OrDesc.Y = In(RuleOrTop);
        OrDesc.Width = static_cast<int16_t>(WindowWidth - Pad - RuleFieldX);
        OrDesc.VisibleRows = 8;
        OrDesc.Placeholder = L"None";
        OrDesc.OnPick = &OnOrPicked;
        OrPicker = WidgetKit::Dropdown::Create(CachedHost, OrDesc);
        if (OrPicker) Attach(RulePage, OrPicker->Widget());

        WidgetKit::Dropdown::Desc BuffDesc = OrDesc;
        BuffDesc.Y = In(RuleBuffTop);
        BuffDesc.VisibleRows = 10;
        BuffDesc.OnPick = &OnBuffPicked;
        BuffPicker = WidgetKit::Dropdown::Create(CachedHost, BuffDesc);
        if (BuffPicker) Attach(RulePage, BuffPicker->Widget());
    }

    void CreateFilterWindow(TLBSWidget* Root) {
        const WidgetKit::WindowDesc Desc{WidgetKit::WindowStyle::Plain, 220, 120, WindowWidth, WindowHeight,
                                         L"Drop Filter", true};
        Window = WidgetKit::CreateGameWindow(CachedHost, Desc);
        WidgetKit::CloseOnEscape(CachedHost, Window);
        if (!Window) return;
        Window->isVisible = false;
        Window->isRestrictedToScreen = true;

        HiddenLabel = AddLabel(Window, WindowWidth - 34 - 120, 15, 120, 2, L"");
        if (HiddenLabel) HiddenLabel->textColor = HintColor;
        ShownHidden = -1;

        EnabledValue = Settings.Enabled;
        EnabledBox = WidgetKit::CreateLabeledCheckbox(CachedHost, Pad, OptionsTop, L"Enabled", 70, &EnabledValue,
                                                      &OnEnabledChanged);
        Attach(Window, EnabledBox);
        ModeHint = AddLabel(Window, Pad, HintTop, ContentWidth, 1, L"");

        AddLabel(Window, Pad, LoadTop + 2, 50, 1, L"Config");
        AddLabel(Window, Pad, SaveTop + 4, 50, 1, L"Name");
        NameBox = WidgetKit::CreateEditBox(CachedHost, Pad + 50, SaveTop, 150, 22);
        Attach(Window, NameBox.Frame);
        if (NameBox.Edit) NameBox.Edit->SetText(Settings.ActiveConfig.c_str());
        AddBlueButton(Window, Pad + 50 + 156, SaveTop - 1, L"Save", &OnSave);

        ListPage = AddPage(Window);
        TEWLabel* ListHeader = AddLabel(ListPage, Pad, In(PickerTop - 20), ContentWidth, 1, L"Items");
        if (ListHeader) ListHeader->textColor = HintColor;

        for (int i = 0; i < VisibleRows; i++) {
            ListRow& Row = Rows[i];
            Row.Slot = i;
            const auto Y = In(static_cast<int16_t>(ListTop + i * RowHeight));
            Row.Icon = WidgetKit::CreateItemIcon(CachedHost, Pad, static_cast<int16_t>(Y + 1), IconSize, -1);
            Attach(ListPage, Row.Icon);
            Row.Name = AddLabel(ListPage, NameX, static_cast<int16_t>(Y + 4), NameWidth, 1, L"");
            Row.Rule = AddGrayButton(ListPage, RuleX, static_cast<int16_t>(Y + 2), RuleWidth, L"Rule", &OnRuleClicked, &Row);
            Row.Remove = AddSpriteButton(ListPage, {{244, 2, 20, 20}, {264, 2, 20, 20}, {244, 22, 20, 20}},
                                         &OnRemoveRow, &Row);
            Place(Row.Remove, RemoveX, Y, RemoveSize, RemoveSize);
        }
        EmptyHint = AddLabel(ListPage, Pad, In(ListTop + 4), ContentWidth, 1, L"Nothing listed yet. Add items above.");
        if (EmptyHint) EmptyHint->textColor = HintColor;

        PrevPage = AddSpriteButton(ListPage, {{476, 71, 12, 19}, {476, 49, 12, 19}, {476, 71, 12, 19}}, &OnPrevPage, nullptr);
        NextPage = AddSpriteButton(ListPage, {{495, 71, 12, 19}, {495, 49, 12, 19}, {495, 71, 12, 19}}, &OnNextPage, nullptr);
        Place(PrevPage, Pad, In(PagerTop), 12, 19);
        Place(NextPage, static_cast<int16_t>(WindowWidth - Pad - 12), In(PagerTop), 12, 19);
        PageLabel = AddLabel(ListPage, Pad + 12, In(PagerTop + 3), ContentWidth - 24, 3, L"");

        StatusLines[0] = AddLabel(Window, Pad, StatusTop, ContentWidth, 1, L"");
        StatusLines[1] = AddLabel(Window, Pad, StatusTop + 18, ContentWidth, 1, L"");

        CreateRulePage();

        WidgetKit::Dropdown::Desc PickerDesc;
        PickerDesc.X = Pad;
        PickerDesc.Y = In(PickerTop);
        PickerDesc.Width = ContentWidth;
        PickerDesc.VisibleRows = 12;
        PickerDesc.Placeholder = L"+ Add item (type to search)";
        PickerDesc.ShowIcons = true;
        PickerDesc.OnPick = &OnItemPicked;
        ItemPicker = WidgetKit::Dropdown::Create(CachedHost, PickerDesc);
        if (ItemPicker) Attach(ListPage, ItemPicker->Widget());

        WidgetKit::Dropdown::Desc ConfigDesc;
        ConfigDesc.X = Pad + 50;
        ConfigDesc.Y = LoadTop;
        ConfigDesc.Width = ContentWidth - 50;
        ConfigDesc.VisibleRows = 8;
        ConfigDesc.Placeholder = L"Load a saved config";
        ConfigDesc.OnPick = &OnConfigPicked;
        ConfigPicker = WidgetKit::Dropdown::Create(CachedHost, ConfigDesc);
        if (ConfigPicker) Attach(Window, ConfigPicker->Widget());

        WidgetKit::Dropdown::Desc ModeDesc;
        ModeDesc.X = Pad + 110;
        ModeDesc.Y = OptionsTop - 1;
        ModeDesc.Width = 117;
        ModeDesc.VisibleRows = 2;
        ModeDesc.Filterable = false;
        ModeDesc.OnPick = &OnModePicked;
        ModePicker = WidgetKit::Dropdown::Create(CachedHost, ModeDesc);
        if (ModePicker) {
            ModePicker->SetItems({L"Blacklist", L"Whitelist"});
            ModePicker->SetSelected(Settings.Current.ListMode == FilterConfig::Mode::Whitelist ? 1 : 0);
            Attach(Window, ModePicker->Widget());
        }

        FillItemPicker();
        RefreshConfigs(Settings.ActiveConfig);
        RefreshModeHint();
        ListScroll = 0;
        RefreshList();
        if (CatalogReady) {
            SetStatus(std::to_wstring(ItemCatalog::All().size()) + L" items to pick from.", HintColor);
        } else {
            SetStatus(L"Couldn't read the game's item list.", RenamedColor, L"Saved lists still filter by id.");
        }
        Attach(Root, Window);
    }

    void CloseDropdowns() {
        for (WidgetKit::Dropdown* Picker : {ItemPicker, ConfigPicker, ModePicker, BuffPicker, OrPicker}) {
            if (Picker) Picker->SetOpen(false);
        }
    }

    void Detach(TLBSWidget* Widget) {
        if (!Widget || !Widget->parent || !Widget->parent->childrenList) return;
        Widget->parent->childrenList->remove(Widget);
        Widget->parent = nullptr;
    }

    void ForgetWindow() {
        Window = nullptr;
        EnabledBox = nullptr;
        ModePicker = nullptr;
        ModeHint = nullptr;
        ConfigPicker = nullptr;
        NameBox = {};
        ItemPicker = nullptr;
        for (ListRow& Row : Rows) Row = {};
        EmptyHint = nullptr;
        PrevPage = nullptr;
        NextPage = nullptr;
        PageLabel = nullptr;
        StatusLines[0] = StatusLines[1] = nullptr;
        HiddenLabel = nullptr;
        ListPage = RulePage = nullptr;
        RuleVnum = 0;
        RuleIcon = nullptr;
        RuleTitle = nullptr;
        BuffPicker = OrPicker = nullptr;
        MinutesBox = {};
        for (TEWLabel*& Label : InfoLabels) Label = nullptr;
        BuffHelp = MinutesHelp = OrHelp = {};
    }

    void TickHints(TLBSWidget* Root, const TickContext& Context) {
        const std::vector<std::wstring>* Lines = nullptr;
        std::vector<std::wstring> Summary;
        if (Window && Window->isVisible) {
            for (const Help* Entry : {&BuffHelp, &MinutesHelp, &OrHelp}) {
                if (Hovered(Entry->Hit)) Lines = &Entry->Lines;
            }
            const auto& Entries = Settings.Current.Entries;
            for (const ListRow& Row : Rows) {
                const int Index = ListScroll + Row.Slot;
                if (!Hovered(Row.Rule) || Index >= static_cast<int>(Entries.size())) continue;
                Summary = RuleSummary(Entries[Index].ShowWhen);
                Lines = &Summary;
            }
        }
        if (Lines) {
            if (GameHint::Create(CachedHost, Root)) GameHint::Show(*Lines, Context.mouseX, Context.mouseY);
            HintShown = true;
        } else if (HintShown) {
            GameHint::Hide();
            HintShown = false;
        }
    }
}

extern "C" {
    __declspec(dllexport) const ModClassRequirement* ModGetRequirements(size_t* OutCount) {
        *OutCount = std::size(Requirements);
        return Requirements;
    }

    __declspec(dllexport) void ModStart(ImGuiContext* Context, const ImGuiMemAllocFunc AllocFunc,
                                        const ImGuiMemFreeFunc FreeFunc, void* AllocUserData,
                                        const ModHost* Host, const uint32_t HostSize) {
        ImGui::SetCurrentContext(Context);
        ImGui::SetAllocatorFunctions(AllocFunc, FreeFunc, AllocUserData);
        CachedHost = Host;
        {
            HMODULE Self = nullptr;
            GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCSTR>(&ModStart), &Self);
            const HRSRC Found = FindResourceA(Self, "ICON", MAKEINTRESOURCEA(10));
            const HGLOBAL Loaded = Found ? LoadResource(Self, Found) : nullptr;
            if (const void* Png = Loaded ? LockResource(Loaded) : nullptr) Pins::SetIcon(Host, "DropFilter", 0, Png, SizeofResource(Self, Found));
        }
        FilterConfig::SetCharacter(FilterConfig::RememberedCharacter());
        Settings = FilterConfig::LoadState();
        RebuildFilter();
        Packet::SubscribePacket(Host, &OnCharacter);
        Packet::SubscribePacket(Host, &OnDrop);
        Packet::SubscribePacket(Host, &OnThrow);
        Packet::SubscribePacket(Host, &OnIn);
        Packet::SubscribePacket(Host, &OnOut);
        Packet::SubscribePacket(Host, &OnPickUp);
        Packet::SubscribePacket(Host, &OnMapChange);
        Packet::SubscribePacket(Host, &OnBuff);
        Host->SetRawPacketObserver(&OnRawPacket);
    }

    __declspec(dllexport) void ModShutdown() {
        if (CachedHost) CachedHost->SetRawPacketObserver(nullptr);
        GameHint::Destroy();
        HintShown = false;
        WidgetKit::Dropdown::CloseAll();
        Detach(Window);
        ForgetWindow();
        AttachedRoot = nullptr;
        CachedHost = nullptr;
    }

    __declspec(dllexport) void ModEarlyTick(const TLBSWidget* RootWidget, const TickContext tickContext) {
        TLBSWidget* Root = const_cast<TLBSWidget*>(RootWidget);
        if (!CachedHost || !Root || !Root->childrenList) return;
        static WidgetKit::WindowRaiser Raiser;
        Raiser.Tick(Window, tickContext);
        if (!tickContext.isPlayerLoaded) {
            WidgetKit::Dropdown::CloseAll();
            Show(Window, false);
            if (HintShown) GameHint::Hide();
            HintShown = false;
            return;
        }

        std::wstring Arrived;
        {
            std::lock_guard Lock(CharacterLock);
            Arrived.swap(ArrivedCharacter);
        }
        if (!Arrived.empty() && Arrived != FilterConfig::RememberedCharacter()) {
            FilterConfig::RememberCharacter(Arrived);
            FilterConfig::SetCharacter(Arrived);
            const bool Seen = FilterConfig::HasCharacterState();
            Settings = FilterConfig::LoadState();
            if (!Seen) FilterConfig::SaveState(Settings);
            RebuildFilter();
            WidgetKit::Dropdown::CloseAll();
            Detach(Window);
            ForgetWindow();
            AttachedRoot = nullptr;
        }

        if (Root != AttachedRoot) {
            WidgetKit::Dropdown::CloseAll();
            GameHint::Destroy();
            HintShown = false;
            ForgetWindow();
            AttachedRoot = Root;
            CreateFilterWindow(Root);
        }
        if (!Window) {
            CachedHost->ReportStatus(ModHealthLevel::Broken, "Couldn't create the filter window.");
            return;
        }
        if (!CatalogReady && !CatalogTried) LoadCatalog();
        if (CatalogReady) {
            CachedHost->ReportStatus(ModHealthLevel::Ok, "");
        } else {
            CachedHost->ReportStatus(ModHealthLevel::Warning, "Game item list not found; the item picker is empty.");
        }

        if (PendingToggle) {
            PendingToggle = false;
            const bool Open = !Window->isVisible;
            if (Open) {
                ShowRulePage(false);
                if (!CatalogReady) FillItemPicker();
                RefreshConfigs(Settings.ActiveConfig);
                RefreshList();
            } else {
                CloseDropdowns();
            }
            Show(Window, Open);
            if (Open) Window->BubbleUp();
        }
        TickHints(Root, tickContext);
        for (WidgetKit::Dropdown* Picker : {ItemPicker, ConfigPicker, ModePicker, BuffPicker, OrPicker}) {
            if (Picker) Picker->Tick(tickContext);
        }
        if (!Window->isVisible) return;

        const int Hidden = HiddenCount.load();
        if (Hidden != ShownHidden && HiddenLabel) {
            ShownHidden = Hidden;
            HiddenLabel->SetText(Hidden > 0 ? (std::to_wstring(Hidden) + L" hidden on this map").c_str() : L"");
        }
        if (RulePage && RulePage->isVisible) {
            ReadMinutes();
            if (const uint64_t Now = GetTickCount64(); Now - InfoAt >= RuleInfoMs) {
                InfoAt = Now;
                RefreshRuleInfo();
            }
        }
    }

    __declspec(dllexport) void ModTick(const TLBSWidget*, const TickContext tickContext) {
        if (CachedHost && tickContext.isPlayerLoaded) {
            for (const std::string& Packet : RecheckRules()) CachedHost->InjectReceiveRawPacket(Packet.c_str());
        }
        Pins::SetLight(Pins::Green, FilterEnabled ? 160 : 0, FilterEnabled ? "Filter on" : nullptr);
        Pins::Tick();
    }

    __declspec(dllexport) void ModToggleMainWindow() {
        PendingToggle = true;
    }
}
