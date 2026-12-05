// Save compatibility: every committed save fixture loads to the same state it
// loaded to before the save container moved to Strata's modules/blobsave
// (Strata#130), re-encodes to the same bytes, and a damaged save is refused
// with the same message. The expected values below were taken from main at
// 27e8e70, before the move, by this same test; it passes unchanged on both.
//
// Every *.save in tests/fixtures must have a line here, so a new fixture is
// checked from the day it is committed. A line is never edited: a save that
// loads differently is a player's save that changed.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "save/save.h"
#include "save/sha256.h"
#include "sim/autopilot.h"
#include "sim/world.h"

using namespace kindling;
namespace fs = std::filesystem;

namespace {

struct Expect {
    const char* file;
    uint64_t fingerprint;  // fingerprint(World) as decoded
    const char* reencoded; // SHA-256 of encodeSave(decoded)
};

const Expect kFixtures[] = {
    {"v1-done.save", 0xeb2bd619a5db582aull, "a8967348f58041cc83c8d61b5af8a3e1d5cbafb523a82c4b54765e9a6e316f01"},
    {"v1-repair.save", 0x2aa5346ae9869620ull, "7a0f8ea2ac9fc92a3e497f5f6e9f9e9c0db3f1e1167c70c0e8a98d8f3cce3dbf"},
};

// SHA-256 of encodeSave() of the autopilot's world after this many ticks:
// what a new save is written as.
struct Written {
    int64_t ticks;
    const char* digest;
};
const Written kWritten[] = {
    {0, "9ad6402f90fd638a1c53b7cc7ff9b1aba161a3a8ee4e2389039fb88d9b3b74e5"},
    {1000, "75b4686da5d4847b2b9ad27f0fcf13b1999fdc8362b6f6feb6539ce1f5582815"},
    {20000, "ab297c06817074954ac868875b77e1685b7e9e56744f185ef939a1a6f90c7ee1"},
};

// The reason a damaged copy of the first fixture is refused.
struct Refusal {
    const char* damage;
    const char* why;
};
const Refusal kRefusals[] = {
    {"empty", "not a Kindling save"},
    {"magic", "not a Kindling save"},
    {"newer-version", "saved by a different version of Kindling (format 99)"},
    {"truncated", "the save is truncated or has extra bytes"},
    {"extra-byte", "the save is truncated or has extra bytes"},
    {"payload-bit", "the save is damaged (its checksum does not match)"},
    {"digest-bit", "the save is damaged (its checksum does not match)"},
};

std::vector<uint8_t> readAll(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

void writeAll(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::string hexOf(const std::vector<uint8_t>& b) { return toHex(sha256(b.data(), b.size())); }

std::vector<uint8_t> damaged(std::vector<uint8_t> b, const std::string& how) {
    if (how == "empty") return {};
    if (how == "magic") b[0] ^= 0x20;
    if (how == "newer-version") b[8] = 99;
    if (how == "truncated") b.pop_back();
    if (how == "extra-byte") b.push_back(0);
    if (how == "payload-bit") b[20] ^= 0x01;
    if (how == "digest-bit") b[b.size() - 1] ^= 0x80;
    return b;
}

World played(int64_t ticks) {
    World w = newWorld(1, GrimeNoise::OneOctave);
    Autopilot pilot;
    while (w.tick < ticks) tick(w, pilot.next(w));
    return w;
}

}  // namespace

int main(int argc, char** argv) {
    const fs::path out = fs::path(argc > 1 ? argv[1] : ".") / "test_save_compat_slots";
    std::error_code ec;
    fs::remove_all(out, ec);
    fs::create_directories(out, ec);
    const std::string dir = KINDLING_FIXTURES;

    // Every committed fixture has an expectation, and every expectation a file.
    std::set<std::string> listed, present;
    for (const Expect& e : kFixtures) listed.insert(e.file);
    for (const auto& entry : fs::directory_iterator(dir))
        if (entry.path().extension() == ".save") present.insert(entry.path().filename().string());
    CHECK(!present.empty());
    CHECK(listed == present);
    for (const std::string& f : present)
        if (!listed.count(f)) std::printf("no expectation for fixture %s\n", f.c_str());

    for (const Expect& e : kFixtures) {
        const std::string path = dir + "/" + e.file;
        World w;
        std::string why;
        const bool ok = decodeSave(readAll(path), w, &why);
        CHECK(ok);
        if (!ok) {
            std::printf("%s refused: %s\n", e.file, why.c_str());
            continue;
        }
        const std::string re = hexOf(encodeSave(w));
        CHECK(fingerprint(w) == e.fingerprint);
        CHECK(re == e.reencoded);
        if (fingerprint(w) != e.fingerprint || re != e.reencoded)
            std::printf("    {\"%s\", 0x%016llxull, \"%s\"},\n", e.file,
                        static_cast<unsigned long long>(fingerprint(w)), re.c_str());

        // Through the slot, as the game loads it: as the current save, and as
        // the previous save behind a damaged current one.
        const std::string slot = (out / e.file).string();
        fs::create_directories(slot, ec);
        writeAll(savePath(slot), readAll(path));
        World loaded;
        LoadResult r = loadSave(slot, loaded);
        CHECK(r.ok && !r.fromPrevious && fingerprint(loaded) == e.fingerprint);
        CHECK(r.message == "Loaded your save.");
        writeAll(previousSavePath(slot), readAll(path));
        writeAll(savePath(slot), damaged(readAll(path), "payload-bit"));
        World fallback;
        r = loadSave(slot, fallback);
        CHECK(r.ok && r.fromPrevious && fingerprint(fallback) == e.fingerprint);
        CHECK(r.message.rfind("Your latest save was refused (", 0) == 0);
    }

    for (const Written& t : kWritten) {
        const std::string d = hexOf(encodeSave(played(t.ticks)));
        CHECK(d == t.digest);
        if (d != t.digest) std::printf("    {%lld, \"%s\"},\n", static_cast<long long>(t.ticks), d.c_str());
    }

    const std::vector<uint8_t> first = readAll(dir + "/" + kFixtures[0].file);
    for (const Refusal& r : kRefusals) {
        World w;
        std::string why;
        CHECK(!decodeSave(damaged(first, r.damage), w, &why));
        CHECK(why == r.why);
        if (why != r.why) std::printf("    {\"%s\", \"%s\"},\n", r.damage, why.c_str());
    }

    TEST_MAIN_END();
}
