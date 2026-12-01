// HIP/HOP packages: the index (assets, ids, names) is read by walking the chunk headers with
// seeks; an asset's bytes are read only when asked for. MN/mnuc.HIP is 179 MB, so the whole
// file is never held (the Python script holds it whole).
#pragma once

#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "bmUtil.h"

namespace bm
{
struct Asset
{
    uint32_t id = 0;
    char type[5] = {0, 0, 0, 0, 0};
    uint32_t off = 0;
    int32_t size = 0;
    std::string name;
};

class Package
{
public:
    explicit Package(const std::string& path);
    const std::string& path() const { return path_; }
    const std::vector<Asset>& assets() const { return assets_; }
    const Asset* byId(uint32_t id) const;
    const Asset* byName(const std::string& lowerName) const;  // the first with that name
    Bytes read(const Asset& a) const;                         // the asset's bytes
    Bytes readPrefix(const Asset& a, size_t n) const;         // at most n bytes of them
    Bytes readRange(const Asset& a, uint64_t off, size_t n) const;  // n bytes at `off` inside the asset

private:
    std::string path_;
    std::vector<Asset> assets_;
    std::map<uint32_t, size_t> byid_;
    std::map<std::string, size_t> byname_;
};

std::string lowerStr(const std::string& s);
// `rel` with forward slashes under `game`; the disc's names differ in case between folders.
std::string findFile(const std::string& game, const std::string& rel);
}  // namespace bm
