#include "CampaignGuestAbi.h"
#include "CampaignGuest.h"

#include <cstdio>
#include <stdexcept>
#include <utility>

namespace
{
constexpr uint32_t objectBase = 0x72000000;
constexpr uint32_t handleStride = 0x100;
constexpr uint32_t handleLimit = 0x10000;
}

CampaignGuestAbi::CampaignGuestAbi(ResolveText text, ResolveCallback callback)
    : resolveText(std::move(text)), resolveCallback(std::move(callback))
{
    if (!resolveText || !resolveCallback)
        throw std::invalid_argument("Campaign ABI needs text and callback resolvers");
}

uint32_t CampaignGuestAbi::objectHandle(void *object)
{
    if (!object)
        return 0;
    auto existing = handles.find(object);
    if (existing != handles.end())
        return existing->second;
    if (objects.size() >= handleLimit)
        throw std::runtime_error("Campaign ABI object capacity exceeded");
    const uint32_t handle = objectBase + uint32_t(objects.size()) * handleStride;
    objects.push_back(object);
    try
    {
        handles.emplace(object, handle);
    }
    catch (...)
    {
        objects.pop_back();
        throw;
    }
    return handle;
}

void *CampaignGuestAbi::objectAt(uint32_t word) const
{
    if (!word)
        return nullptr;
    const auto alias = aliases.find(word);
    if (alias != aliases.end())
        return alias->second;
    if (word < objectBase || (word - objectBase) % handleStride ||
        (word - objectBase) / handleStride >= objects.size())
        throw std::runtime_error("Invalid campaign object handle");
    return objects[(word - objectBase) / handleStride];
}

void CampaignGuestAbi::bindObjectAlias(uint32_t word, void *object)
{
    if (word < objectBase || (word - objectBase) % handleStride == 0 ||
        (word - objectBase) / handleStride >= objects.size())
        throw std::runtime_error("Invalid campaign object alias");
    aliases[word] = object;
}

std::vector<CataScriptArg> CampaignGuestAbi::decode(const CampaignGuest &guest, uint32_t stack,
                                                      std::string_view signature) const
{
    if (signature.size() > 16)
        throw std::invalid_argument("Invalid campaign ABI signature");
    std::vector<CataScriptArg> args;
    args.reserve(signature.size());
    for (const char type : signature)
    {
        const uint32_t word = guest.readWord(stack);
        stack += 4;
        CataScriptArg arg{};
        switch (type)
        {
        case 'n':
            arg.kind = CATA_ARG_NUMBER;
            arg.value.number = static_cast<int32_t>(word);
            break;
        case 'o':
            arg.kind = CATA_ARG_OBJECT;
            arg.value.object = objectAt(word);
            break;
        case 's':
        case 'l':
            arg.kind = CATA_ARG_TEXT;
            arg.value.text = resolveText(word, type == 'l');
            if (!arg.value.text)
                throw std::runtime_error("Invalid original campaign text reference");
            break;
        case 'c':
            arg.kind = CATA_ARG_CALLBACK;
            arg.value.callback = resolveCallback(word);
            if (!arg.value.callback)
            {
                char message[96];
                std::snprintf(message, sizeof(message), "Unregistered original campaign callback %08X", word);
                throw std::runtime_error(message);
            }
            break;
        default:
            throw std::invalid_argument("Unknown campaign ABI argument type");
        }
        args.push_back(arg);
    }
    return args;
}

uint32_t CampaignGuestAbi::encode(CataScriptArg result)
{
    switch (result.kind)
    {
    case CATA_ARG_NUMBER:
        return static_cast<uint32_t>(result.value.number);
    case CATA_ARG_OBJECT:
        return objectHandle(result.value.object);
    default:
        throw std::runtime_error("Campaign engine returned a value it cannot represent");
    }
}
