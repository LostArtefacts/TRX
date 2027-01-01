#include <trx/game/mods/description.h>

#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/debug.h>
#include <trx/game/game_strings/entries.h>
#include <trx/game/mods.h>

// Returns the sentence that says why the mod does not apply, for a mod that
// fails on its own, or nullptr for any other mod.
static const char *M_DescribeOwnReason(const int32_t index)
{
    switch (GameMods_GetReason(index)) {
    case GAME_MOD_REASON_CYCLE:
        return GS("settings/mods/fails/cycle");
    case GAME_MOD_REASON_MOUNT_FAILED:
        return GS("settings/mods/fails/mount_failed");
    case GAME_MOD_REASON_SCRIPT_FAILED:
        return GS("settings/mods/fails/script_failed");
    default:
        return nullptr;
    }
}

// Returns the sentence that says which required mod the mod lacks and why,
// or nullptr where it lacks none. It names an installed mod by the name the
// player knows it by, a mod that is not installed by its id, and a hidden mod
// not at all.
static char *M_DescribeNeeds(const int32_t index, const char *const lang)
{
    const GAME_MOD_MISSING *const missing = GameMods_GetMissing(index);
    if (missing == nullptr) {
        return nullptr;
    }
    const int32_t needed = missing->index;
    if (needed == GAME_MOD_NONE) {
        return String_Format(
            GS("settings/mods/needs/not_installed"), missing->id);
    }
    if (GameMods_IsHidden(needed)) {
        return Memory_DupStr(
            missing->reason == GAME_MOD_REASON_SCRIPT_FAILED
                ? GS("settings/mods/needs/hidden_script_failed")
                : GS("settings/mods/needs/hidden"));
    }
    const char *format = nullptr;
    switch (missing->reason) {
    case GAME_MOD_REASON_SWITCHED_OFF:
        format = GS("settings/mods/needs/switched_off");
        break;
    case GAME_MOD_REASON_LACKS_REQUIREMENT:
        format = GS("settings/mods/needs/lacks_requirement");
        break;
    case GAME_MOD_REASON_CYCLE:
        format = GS("settings/mods/needs/cycle");
        break;
    case GAME_MOD_REASON_MOUNT_FAILED:
        format = GS("settings/mods/needs/mount_failed");
        break;
    case GAME_MOD_REASON_SCRIPT_FAILED:
        format = GS("settings/mods/needs/script_failed");
        break;
    default:
        ASSERT_FAIL();
    }
    char *const name = GameMods_GetName(needed, lang);
    char *const needs = String_Format(format, name);
    Memory_Free(name);
    return needs;
}

// Appends the paragraph to the text, which may be nullptr, and frees the
// text.
static char *M_AddParagraph(char *const text, const char *const paragraph)
{
    if (paragraph == nullptr) {
        return text;
    }
    char *const joined = text != nullptr
        ? String_Format("%s\n\n%s", text, paragraph)
        : Memory_DupStr(paragraph);
    Memory_Free(text);
    return joined;
}

char *GameModDescription_GetReasonText(
    const int32_t index, const char *const lang)
{
    const char *const own = M_DescribeOwnReason(index);
    if (own != nullptr) {
        return Memory_DupStr(own);
    }
    return M_DescribeNeeds(index, lang);
}

char *GameModDescription_Build(const int32_t index, const char *const lang)
{
    char *const reason_text = GameModDescription_GetReasonText(index, lang);
    char *text = GameMods_GetDescription(index, lang);
    text = M_AddParagraph(text, reason_text);
    text = M_AddParagraph(text, GS("settings/mods/next_start"));
    Memory_Free(reason_text);
    return text;
}
