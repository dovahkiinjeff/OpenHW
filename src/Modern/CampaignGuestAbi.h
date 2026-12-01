#pragma once

#include "CataclysmScriptBridge.h"

#include <cstdint>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <vector>

class CampaignGuest;

// The host owns all C++ objects. Guest code sees stable 32-bit handles and
// original binary addresses, never truncated native pointers.
class CampaignGuestAbi
{
public:
    using ResolveText = std::function<const char *(uint32_t address, bool localized)>;
    using ResolveCallback = std::function<CataScriptCallback(uint32_t address)>;

    explicit CampaignGuestAbi(ResolveText text, ResolveCallback callback);
    uint32_t objectHandle(void *object);
    void bindObjectAlias(uint32_t word, void *object);
    void *objectAt(uint32_t word) const;
    std::vector<CataScriptArg> decode(const CampaignGuest &guest, uint32_t stack,
                                      std::string_view signature) const;
    uint32_t encode(CataScriptArg result);

private:
    ResolveText resolveText;
    ResolveCallback resolveCallback;
    std::vector<void *> objects;
    std::unordered_map<void *, uint32_t> handles;
    std::unordered_map<uint32_t, void *> aliases;
};
