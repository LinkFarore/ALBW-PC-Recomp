// The game's own text, read from the player's dump: item names and the
// Items screen's descriptions, for the port's own menus.  MSBT messages
// in the text archives (<region prefix><language>/LanguageBoot.szs).
#pragma once

#include "albw_romfs_patch.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace albw {

class GameText {
public:
    // Every message in `archive` (e.g. "US_English/LanguageBoot.szs") whose
    // label starts with one of `prefixes`.  Returns a line for the log.
    std::string Load(RomFsPatcher& romfs, const std::string& archive, const std::vector<std::string>& prefixes);
    // The same from a SARC's bytes (already Yaz0-decoded).
    std::string LoadArchive(const std::vector<uint8_t>& sarc, const std::vector<std::string>& prefixes);

    // The message as the game shows it: inserted names filled in (items,
    // people), the button icons kept (U+E000..U+E005: A B X Y L R; see
    // UiPainter::SetButtonGlyphs), colours and other control codes left out.
    // Empty if there's none.
    const std::u16string& Get(std::string_view label) const;
    bool Has(std::string_view label) const { return mText.count(label) != 0; }
    // Every character the loaded messages use (for the lettering).
    std::u32string Characters() const;

private:
    std::u16string Resolve(const std::vector<uint8_t>& raw) const;
    std::map<std::string, std::vector<uint8_t>, std::less<>> mRaw;  // the message's UTF-16, tags and all
    std::map<std::string, std::u16string, std::less<>> mText;       // resolved
    // The tables names are inserted from, in message order: the item names
    // (capitalised and in a sentence) and people's names.
    std::vector<std::vector<uint8_t>> mItemNamesUpper, mItemNamesLower, mPeople;
};

// The text folder for the running region and a language ("US_English").
std::string TextFolder(GameLanguage language);

}  // namespace albw
