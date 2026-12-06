#ifndef IGECKO_MEMORY_H
#define IGECKO_MEMORY_H

#include <types.h>

// The field tables are included at the end of the game's unity files (gecko/roots_*.inc),
// after game code such as xParGroup.cpp has defined a clamp() macro; the C++ library uses
// that name (libc++ on Android), so the macro is set aside around the standard headers.
#pragma push_macro("clamp")
#undef clamp
#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>
#pragma pop_macro("clamp")

namespace Gecko
{
enum FieldFlag : U32
{
    Table = 1,
    Save = 2,
    NextLoad = 4,
    ReadOnly = 8,
    EndRow = 16,
    ZeroTail = 32,
    Startup = 64,
    ScaleArray = 128,
    Pad = 256,
    Preserve = 512,
    SignExtend = 1024,
    // A global the game sets once at start-up: put back when codes turn off, as a table.
    RestoreGlobal = 2048,
    // As RestoreGlobal, but only while the field still holds what the code left there: a port
    // cheat or setting that changed it since keeps its value.
    RestoreIfUnchanged = 4096,
};

constexpr U32 Restorable = Table | RestoreGlobal | RestoreIfUnchanged;

struct Field
{
    U32 address;
    U32 width;
    const char* name;
    U32 flags;
    const void* object;
    uint64_t (*read)(const void*);
    void (*write)(const void*, uint64_t);
    U32 maximum;
    const void* (*readPointer)(const void*);
    void (*writePointer)(const void*, const void*);
};

template<class T>
uint64_t getBits(const void* object)
{
    using Bits = typename std::conditional<sizeof(T) == 1, uint8_t,
                 typename std::conditional<sizeof(T) == 2, uint16_t,
                 typename std::conditional<sizeof(T) == 4, uint32_t, uint64_t>::type>::type>::type;
    Bits bits = 0;
    static_assert(sizeof(Bits) == sizeof(T), "Expected a scalar");
    std::memcpy(&bits, object, sizeof(bits));
    return bits;
}

template<class T>
void putBits(const void* object, uint64_t bits)
{
    using Bits = typename std::conditional<sizeof(T) == 1, uint8_t,
                 typename std::conditional<sizeof(T) == 2, uint16_t,
                 typename std::conditional<sizeof(T) == 4, uint32_t, uint64_t>::type>::type>::type;
    const Bits nativeBits = static_cast<Bits>(bits);
    std::memcpy(const_cast<T*>(static_cast<const T*>(object)), &nativeBits, sizeof(nativeBits));
}

template<class T>
Field scalar(U32 addr, U32 width, const char* name, T& value, U32 flags = 0,
             U32 maximum = UINT32_MAX)
{
    static_assert(std::is_arithmetic<T>::value || std::is_enum<T>::value, "Expected a scalar");
    // Integral fields can widen on LP64. Float, enum and bool images require equal widths.
    if (width != sizeof(T))
    {
        if (sizeof(T) < width || !std::is_integral<T>::value || std::is_same<T, bool>::value)
            flags |= ReadOnly;
        if (std::is_signed<T>::value)
            flags |= SignExtend;
    }
    if (std::is_const<T>::value)
        flags |= ReadOnly;
    if (std::is_same<typename std::remove_cv<T>::type, bool>::value)
        maximum = 1;
    return { addr, width, name, flags, &value, getBits<T>,
             flags & ReadOnly ? nullptr : putBits<T>, maximum, nullptr, nullptr };
}

template<class T>
const void* getPointer(const void* object)
{
    return *static_cast<T* const*>(object);
}

template<class T>
void putPointer(const void* object, const void* value)
{
    *const_cast<T**>(static_cast<T* const*>(object)) = const_cast<T*>(static_cast<const T*>(value));
}

template<class T>
Field pointer(U32 addr, const char* name, T*& value, U32 flags, bool writable = false)
{
    return { addr, 4, name, flags | (writable ? 0U : ReadOnly), &value, nullptr, nullptr,
             UINT32_MAX, getPointer<T>, writable ? putPointer<T> : nullptr };
}

constexpr U32 Mem1 = 0x80000000;
constexpr U32 ScratchStart = 0x817FF000;
constexpr U32 Mem1End = 0x81800000;
constexpr U32 PadStart = 0x803A9760;
constexpr U32 CameraVelocity = 0x804B0AF0;

struct Address
{
    U32 value;
    U32 dynamic = 0; // A registered pointer slot, with value as the offset in the pointee.
    U32 end = 0; // Exclusive end of a translated reference. Zero for a literal address.
};

struct Memory
{
    std::vector<Field> fields;
    U8 scratch[Mem1End - ScratchStart] = {};
    U8 pad[48] = {};
    std::vector<Field> (*cameraFields)(bool) = nullptr;
};

void registerGame(Memory& memory);
void refreshPad(Memory& memory);
U16 padButtons(U32 on);
const char* refusedAddress(U32 address, bool& patch);

struct Image
{
    Field field;
    uint64_t before;
    uint64_t after;
};

struct Effect
{
    std::vector<Image> images;
    std::string text;
    bool patch = false;
    bool save = false;
    bool nextLoad = false;
    bool startup = false;
};

class Transaction
{
public:
    Transaction(Memory& memory, bool check) : memory(memory), checking(check) {}

    bool read(Address address, U32 width, U32& bits, Effect& effect);
    bool write(Address address, const U8* bytes, U32 count, Effect& effect);
    bool dereference(Address slot, Address& target, Effect& effect);
    void commit(std::vector<Image>& restores);
    const std::vector<Image>& staged() const { return pending; }

private:
    bool fieldAt(Address address, Field& field, Effect& effect);
    bool image(const Field& field, uint64_t& bits, Effect& effect);
    bool validate(const Image& image, Effect& effect);
    Memory& memory;
    bool checking;
    U32 remainingBytes = 16384;
    std::vector<Image> pending;
    std::unordered_map<const void*, size_t> pendingIndex; // field object -> pending entry
    std::vector<Field> velocity;
};

void restoreTables(Memory& memory, std::vector<Image>& restores);
}

#endif
