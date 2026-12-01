#include "CampaignGuest.h"
#include "CampaignGuestAbi.h"
#include "CataclysmData.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>

#include <windows.h>
#include <bcrypt.h>

namespace
{
constexpr uint32_t originalInit = 0x005e4c60;
constexpr uint32_t originalWatch = 0x005e50d0;
constexpr uint32_t currentTeamPointer = 0x00a43ee8;
constexpr uint32_t scopeWord = 0x00c3749c;
constexpr uint32_t scopeHash = 0x00c374a0;
constexpr uint32_t languageWord = 0x00a6b00c;
constexpr uint32_t objectMemory = 0x72000000;
constexpr uint32_t objectMemorySize = 0x01000000;
constexpr uint32_t teamSelection = 0x1c;
constexpr uint32_t teamMessageList = 0x50;
constexpr uint32_t teamLabel = 0x58;
constexpr uint32_t teamMessageStorage = 0x80;

struct CampaignApi
{
    uint32_t address;
    const char *signature;
};

struct CampaignEntry
{
    uint32_t address;
    CataScriptCallback callback;
};

template <uint32_t Address> void invokeCallback();

#include "CataclysmMission03GuestAbi.inc"

CataScriptCallback callbackAt(uint32_t address)
{
    const auto found = std::lower_bound(std::begin(callbacks), std::end(callbacks), address,
        [](const CampaignEntry &entry, uint32_t target) { return entry.address < target; });
    return found != std::end(callbacks) && found->address == address ? found->callback : nullptr;
}

std::vector<uint8_t> verifiedImage()
{
    constexpr std::array<uint8_t, 32> expected{
        0xf0, 0x3d, 0x9a, 0x3e, 0xf2, 0x6f, 0x74, 0xc0,
        0x49, 0x16, 0xb8, 0xd1, 0x7d, 0x34, 0x4c, 0xdc,
        0xf0, 0xb5, 0xac, 0xd0, 0x40, 0xdd, 0x29, 0x24,
        0xcd, 0x74, 0x99, 0xaf, 0x6e, 0xef, 0x3e, 0xd4
    };
    size_t size = 0;
    const auto *bytes = static_cast<const uint8_t *>(hwCataOriginalExecutableView(&size));
    if (!bytes || !size || size > 32 * 1024 * 1024)
        throw std::runtime_error("No owned Cataclysm executable is mounted");
    BCRYPT_ALG_HANDLE sha = nullptr;
    if (BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
        throw std::runtime_error("Cannot open SHA-256 provider");
    std::array<uint8_t, 32> digest{};
    const auto result = BCryptHash(sha, nullptr, 0, const_cast<uint8_t *>(bytes),
                              static_cast<ULONG>(size), digest.data(),
                              static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(sha, 0);
    if (result < 0 || digest != expected)
        throw std::runtime_error("The owned Cataclysm executable version does not match the campaign ABI");
    return {bytes, bytes + size};
}

class Mission03Guest
{
public:
    Mission03Guest()
        : abi([](uint32_t address, bool) { return hwCataOriginalText(address); }, callbackAt),
          cpu(verifiedImage(), {{0x005e1160, 0x005e55b0},
                                {0x005f4730, 0x005f474d}, {0x006063f0, 0x00606441},
                                {0x00613940, 0x00613968}, {0x0062ca80, 0x0062ca99},
                                {0x00652ef0, 0x00652f09}, {0x0065f6f0, 0x0065f718}},
              [this](uint32_t address, CampaignGuest &guest, uint32_t stack) {
                  return call(address, guest, stack);
              })
    {
        cpu.mapData(objectMemory, objectMemorySize);
    }

    void run(uint32_t address)
    {
        const uint32_t parentScope = cpu.readWord(scopeWord);
        const uint32_t parentHash = cpu.readWord(scopeHash);
        synchronizeTeam();
        cpu.writeWord(languageWord, cataScriptOriginalLanguage());
        cpu.run(address);
        cpu.writeWord(scopeWord, parentScope);
        cpu.writeWord(scopeHash, parentHash);
    }

private:
    void synchronizeTeam()
    {
        void *team = cataScriptCurrentTeam();
        const uint32_t handle = abi.objectHandle(team);
        cpu.writeWord(currentTeamPointer, handle);
        if (handle)
        {
            abi.bindObjectAlias(handle + teamSelection, cataScriptCurrentShips());
            cpu.writeWord(handle + teamLabel, cataScriptCurrentTeamHash());
            cpu.writeWord(handle + teamMessageList, handle + teamMessageStorage);
            cpu.writeWord(handle + teamMessageStorage, cataScriptMessageCount());
        }
    }

    uint32_t call(uint32_t address, CampaignGuest &guest, uint32_t stack)
    {
        const auto found = std::lower_bound(std::begin(engineApis), std::end(engineApis), address,
            [](const CampaignApi &entry, uint32_t target) { return entry.address < target; });
        if (found == std::end(engineApis) || found->address != address || !found->signature)
        {
            char message[96];
            std::snprintf(message, sizeof(message), "Unsupported original engine operation %08X", address);
            throw std::runtime_error(message);
        }
        cataScriptScope(guest.readWord(scopeWord) == 0);
        const auto args = abi.decode(guest, stack, found->signature);
        const auto result = cataScriptDispatch(address, args.data(), unsigned(args.size()));
        synchronizeTeam();
        return abi.encode(result);
    }

    CampaignGuestAbi abi;
    CampaignGuest cpu;
};

std::unique_ptr<Mission03Guest> script;

Mission03Guest &runtime()
{
    if (!script)
        script = std::make_unique<Mission03Guest>();
    return *script;
}

template <uint32_t Address>
void invokeCallback()
{
    try
    {
        runtime().run(Address);
    }
    catch (const std::exception &error)
    {
        char message[256];
        std::snprintf(message, sizeof(message), "Mission 3 original callback %08X: %s", Address, error.what());
        cataScriptFault(message);
    }
}
}

extern "C" int cataMission03Ready()
{
    for (const auto &entry : engineApis)
    {
        if (!entry.signature)
            return 0;
    }
    try
    {
        runtime();
        return 1;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "[Cataclysm Mission 3] %s\n", error.what());
        return 0;
    }
}

extern "C" void cataMission03Init()
{
    script.reset();
    invokeCallback<originalInit>();
}

extern "C" void cataMission03Watch()
{
    invokeCallback<originalWatch>();
}

extern "C" const void **cataMission03FunctionTable()
{
    static auto table = [] {
        std::array<const void *, std::size(callbacks) + 1> entries{};
        for (size_t i = 0; i < std::size(callbacks); ++i)
            entries[i] = reinterpret_cast<const void *>(callbacks[i].callback);
        return entries;
    }();
    return table.data();
}
