#include "iGeckoMemory.h"

#include <algorithm>
#include <cstdio>

namespace Gecko
{
namespace
{
bool error(Effect& effect, const std::string& message)
{
    effect.text = message;
    return false;
}

const Field* at(const Memory& memory, U32 address)
{
    auto next = std::upper_bound(memory.fields.begin(), memory.fields.end(), address,
                                 [](U32 value, const Field& field) { return value < field.address; });
    if (next == memory.fields.begin())
        return nullptr;
    const Field& field = *--next;
    return address - field.address < field.width ? &field : nullptr;
}

const Field* scaleAt(const Memory& memory, uint64_t address)
{
    if (address > UINT32_MAX)
        return nullptr;
    const Field* field = at(memory, static_cast<U32>(address));
    return field && field->address == address && (field->flags & ScaleArray) ? field : nullptr;
}

void store(Memory& memory, const Field& field, uint64_t bits)
{
    if (field.writePointer)
    {
        const Field* target = scaleAt(memory, bits);
        field.writePointer(field.object, target ? target->object : nullptr);
    }
    else
    {
        if ((field.flags & SignExtend) && field.width < 8)
        {
            const uint64_t sign = uint64_t(1) << (8 * field.width - 1);
            bits = (bits ^ sign) - sign;
        }
        field.write(field.object, bits);
    }
}
}

const char* refusedAddress(U32 addr, bool& patch)
{
    patch = false;
    if (addr >= Mem1 && addr < 0x80003100)
        return "console system area";
    if (addr >= 0x80003100 && addr < 0x800055E8)
    {
        patch = true;
        return "PowerPC startup code or kit code cave";
    }
    if (addr >= 0x800055E8 && addr < 0x800057E0)
        return "console exception tables";
    if (addr >= 0x800057E0 && addr < 0x8035F4B0)
    {
        patch = true;
        return "PowerPC game code";
    }
    if (addr >= 0x8035F4C0 && addr < 0x8035F50C)
        return "console constructor or destructor table";
    if ((addr >= 0x8035F540 && addr < 0x8037F688) || (addr >= 0x804B2440 && addr < 0x804B4FE4))
    {
        patch = true;
        return "constant or string without a registered port field";
    }
    if ((addr >= 0x8037F6A0 && addr < 0x804B0058) ||
        (addr >= 0x804B0060 && addr < 0x804B08B0) ||
        (addr >= 0x804B08C0 && addr < 0x804B2434) ||
        (addr >= 0x804B5000 && addr < 0x804B51A4))
        return "retail data field has no port mapping";
    if (addr >= 0x804B51A4 && addr < ScratchStart)
        return "address is in the retail heap and moves between runs";
    return "address is outside a supported retail section";
}

bool Transaction::fieldAt(Address address, Field& field, Effect& effect)
{
    if (address.end && address.value >= address.end)
        return error(effect, "offset is outside the translated pointee");
    if (address.dynamic)
    {
        if (address.dynamic != CameraVelocity || !memory.cameraFields)
            return error(effect, "pointee type has no field map");
        if (velocity.empty())
            velocity = memory.cameraFields(checking);
        if (velocity.empty())
            return error(effect, "player velocity pointer is unavailable");
        for (const Field& component : velocity)
        {
            if (address.value >= component.address &&
                address.value - component.address < component.width)
            {
                field = component;
                return true;
            }
        }
        return error(effect, "offset is past xVec3 (12 retail bytes)");
    }

    if (address.value >= ScratchStart && address.value < Mem1End)
    {
        field = scalar(address.value, 1, "code scratch", memory.scratch[address.value - ScratchStart]);
        return true;
    }
    if (address.value >= PadStart && address.value - PadStart < sizeof(memory.pad))
    {
        const U32 offset = address.value - PadStart;
        // Keep the two-byte button word together for condition reports.
        if (offset % 12 < 2)
        {
            const U32 start = offset - offset % 12;
            field = { PadStart + start, 2, "sPadData.button", Pad | ReadOnly,
                      &memory.pad[start], nullptr, nullptr, UINT32_MAX, nullptr, nullptr };
        }
        else
        {
            field = scalar(address.value, 1, "sPadData", memory.pad[offset], Pad | ReadOnly);
        }
        return true;
    }
    if (const Field* found = at(memory, address.value))
    {
        field = *found;
        return true;
    }

    const char* reason = refusedAddress(address.value, effect.patch);
    char message[160];
    std::snprintf(message, sizeof(message), "0x%08X: %s", address.value, reason);
    return error(effect, message);
}

bool Transaction::image(const Field& field, uint64_t& bits, Effect& effect)
{
    if (field.flags & Pad && field.width == 2)
    {
        const U8* data = static_cast<const U8*>(field.object);
        bits = (U32(data[0]) << 8) | data[1];
        return true;
    }
    const auto staged = pendingIndex.find(field.object);
    if (staged != pendingIndex.end())
    {
        bits = pending[staged->second].after;
        return true;
    }
    if (field.readPointer)
    {
        const void* target = field.readPointer(field.object);
        bits = 0;
        if (!target)
            return true;
        for (const Field& candidate : memory.fields)
        {
            if (candidate.object == target && (candidate.flags & ScaleArray))
            {
                bits = candidate.address;
                return true;
            }
        }
        return error(effect, std::string(field.name) + ": pointer has no registered retail identity");
    }
    bits = field.read(field.object);
    if (field.width < 8)
        bits &= (uint64_t(1) << (8 * field.width)) - 1;
    return true;
}

bool Transaction::read(Address address, U32 width, U32& bits, Effect& effect)
{
    bits = 0;
    for (U32 offset = 0; offset < width; ++offset)
    {
        Field field;
        uint64_t data;
        const Address byte = { address.value + offset, address.dynamic, address.end };
        if (byte.value < address.value || !fieldAt(byte, field, effect) || !image(field, data, effect))
            return false;
        bits = (bits << 8) | ((data >> (8 * (field.width - 1 - (byte.value - field.address)))) & 0xFF);
        if (effect.text.empty())
            effect.text = field.name;
    }
    return true;
}

bool Transaction::validate(const Image& entry, Effect& effect)
{
    const Field& field = entry.field;
    if (field.flags & EndRow)
        return error(effect, std::string(field.name) + ": end-marker row is protected");
    if (field.flags & ZeroTail)
    {
        if (entry.after != 0 || (effect.images.front().field.flags & ZeroTail))
            return error(effect, std::string(field.name) + ": end-marker row is protected");
        return true;
    }
    if (field.flags & Preserve)
    {
        if (entry.before != entry.after)
            return error(effect, std::string(field.name) + ": table row identifier is protected");
        return true;
    }
    if (field.flags & Pad)
        return true;
    if (field.flags & ReadOnly)
        return error(effect, std::string(field.name) + ": field is read-only");
    if (field.writePointer)
    {
        if (entry.after && !scaleAt(memory, entry.after))
            return error(effect, std::string(field.name) + ": pointer needs a registered pickup scale array");
    }
    else if (field.maximum != UINT32_MAX && entry.after > field.maximum)
    {
        return error(effect, std::string(field.name) + ": value is outside the supported range");
    }
    return true;
}

bool Transaction::write(Address address, const U8* bytes, U32 count, Effect& effect)
{
    effect.images.clear();
    if (count > remainingBytes)
        return error(effect, "code exceeds the per-run write budget");
    remainingBytes -= count;
    for (U32 offset = 0; offset < count; ++offset)
    {
        const Address byte = { address.value + offset, address.dynamic, address.end };
        if (byte.value < address.value)
            return error(effect, "write crosses the address limit");
        if (effect.images.empty() || byte.value >= effect.images.back().field.address +
                                                     effect.images.back().field.width)
        {
            Field field;
            uint64_t bits;
            if (!fieldAt(byte, field, effect) || !image(field, bits, effect))
                return false;
            effect.images.push_back({ field, bits, bits });
        }
        Image& entry = effect.images.back();
        const U32 shift = 8 * (entry.field.width - 1 - (byte.value - entry.field.address));
        entry.after = (entry.after & ~(uint64_t(0xFF) << shift)) | (uint64_t(bytes[offset]) << shift);
    }
    for (const Image& entry : effect.images)
    {
        if (!validate(entry, effect))
            return false;
    }
    effect.text.clear();
    for (const Image& entry : effect.images)
    {
        const U32 flags = entry.field.flags;
        const bool ignored = flags & (Pad | ZeroTail | Preserve);
        effect.save |= !ignored && (flags & Save);
        effect.nextLoad |= !ignored && (flags & NextLoad);
        effect.startup |= !ignored && (flags & Startup);
        if (!effect.text.empty())
            effect.text += ", ";
        effect.text += entry.field.name;
        if (ignored)
            effect.text += " (unchanged)";
        if (!ignored && entry.after != entry.before)
        {
            char change[64];
            std::snprintf(change, sizeof(change), " %llX -> %llX",
                          static_cast<unsigned long long>(entry.before),
                          static_cast<unsigned long long>(entry.after));
            effect.text += change;
            const auto saved = pendingIndex.emplace(entry.field.object, pending.size());
            if (saved.second)
                pending.push_back(entry);
            else
                pending[saved.first->second].after = entry.after;
        }
    }
    return true;
}

bool Transaction::dereference(Address slot, Address& target, Effect& effect)
{
    if (!slot.dynamic && slot.value == CameraVelocity && memory.cameraFields)
    {
        target = { 0, CameraVelocity, 12 };
        effect.text = "zcam_playervel";
        return true;
    }
    Field field;
    uint64_t bits;
    if (!fieldAt(slot, field, effect))
        return false;
    if (field.address != slot.value || !field.readPointer)
        return error(effect, std::string(field.name) + ": address is not a mapped pointer slot");
    if (!image(field, bits, effect))
        return false;
    if (!bits && !checking)
        return error(effect, std::string(field.name) + ": pointer is null");
    if (!bits)
        return error(effect, std::string(field.name) + ": static pointee cannot be checked while null");
    // The only writable pointer slots are F32* members of the pickup scale table.
    const U32 address = static_cast<U32>(bits);
    target = { address, 0, address + 5 * 4 };
    effect.text = field.name;
    return true;
}

void Transaction::commit(std::vector<Image>& restores)
{
    for (const Image& entry : pending)
    {
        if (entry.before == entry.after)
            continue;
        if (entry.field.flags & Restorable)
        {
            const auto existing = std::find_if(restores.begin(), restores.end(), [&](const Image& item) {
                return item.field.object == entry.field.object;
            });
            // Keep the first image's before; after follows what the code left last.
            if (existing == restores.end())
                restores.push_back(entry);
            else
                existing->after = entry.after;
        }
        store(memory, entry.field, entry.after);
    }
}

void restoreTables(Memory& memory, std::vector<Image>& restores)
{
    for (const Image& entry : restores)
    {
        if ((entry.field.flags & RestoreIfUnchanged) && entry.field.read)
        {
            uint64_t bits = entry.field.read(entry.field.object);
            if (entry.field.width < 8)
                bits &= (uint64_t(1) << (8 * entry.field.width)) - 1;
            if (bits != entry.after)
                continue;
        }
        store(memory, entry.field, entry.before);
    }
    restores.clear();
}

U16 padButtons(U32 on)
{
    static const struct { U32 port; U16 retail; } buttons[] = {
        { 0x80, 0x1 }, { 0x20, 0x2 }, { 0x40, 0x4 }, { 0x10, 0x8 },
        { 0x100000, 0x10 }, { 0x1000, 0x20 }, { 0x100, 0x40 },
        { 0x2000, 0x30 }, { 0x200, 0x50 },
        { 0x10000, 0x100 }, { 0x80000, 0x200 }, { 0x20000, 0x400 },
        { 0x40000, 0x800 }, { 0x1, 0x1000 },
    };
    U16 result = 0;
    for (const auto& button : buttons)
        if (on & button.port)
            result |= button.retail;
    return result;
}
}
