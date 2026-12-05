#include "save/save.h"

#include <type_traits>
#include <utility>

#include "strata/blobsave/bytes.hpp"
#include "strata/blobsave/container.hpp"
#include "strata/blobsave/slot.hpp"

namespace blobsave = strata::blobsave;

namespace kindling {

namespace {

// Kindling's container (strata::blobsave, where it now lives): the magic,
// the one version read, and a checksum over the payload.
const blobsave::Format kFormat{{'K', 'I', 'N', 'D', 'L', 'I', 'N', 'G'}, kSaveVersion, kSaveVersion,
                               blobsave::Checksum::Payload};
constexpr uint64_t kMaxCount = 1u << 24;  // no list in a save is longer; anything longer is damage

// Writes little-endian (strata::blobsave), and lists with their length.
struct Writer : blobsave::Writer {
    using blobsave::Writer::bytes;
    void count(size_t n) { raw(n, 8); }
    void bytes(const std::vector<uint8_t>& b) {
        count(b.size());
        out.insert(out.end(), b.begin(), b.end());
    }
};

// Reads little-endian, refusing to read past the end (strata::blobsave).
struct Reader : blobsave::Reader {
    using blobsave::Reader::Reader;
    using blobsave::Reader::bytes;
    size_t count() {
        const uint64_t c = raw(8);
        if (c > kMaxCount) ok = false;
        return ok ? static_cast<size_t>(c) : 0;
    }
    void bytes(std::vector<uint8_t>& b) {
        const size_t c = count();
        if (!ok || n - at < c) {
            ok = false;
            return;
        }
        b.assign(p + at, p + at + c);
        at += c;
    }
};

// One description of the save's fields, used both ways.
template <class IO>
struct Fields {
    IO& io;
    static constexpr bool kWriting = std::is_same_v<IO, Writer>;

    template <class T>
    void v(T& x) { io.value(x); }
    void v(Vec3& p) {
        v(p.x);
        v(p.y);
        v(p.z);
    }
    void v(std::vector<uint8_t>& b) { io.bytes(b); }
    template <class T, class F>
    void list(std::vector<T>& xs, F each) {
        size_t c = xs.size();
        if constexpr (kWriting) io.count(c);
        else {
            c = io.count();
            xs.assign(c, T{});
        }
        for (T& x : xs) each(x);
    }
    void debris(Debris& d) {
        v(d.id);
        v(d.kind);
        v(d.pos);
        v(d.yaw);
        v(d.hauled);
    }
    void item(Item& it) {
        v(it.id);
        v(it.kind);
        v(it.place);
        v(it.pos);
        v(it.yaw);
    }
    void hearth(Hearth& h) {
        v(h.ash);
        v(h.kindlingLaid);
        v(h.logsLaid);
        v(h.lit);
        v(h.fire);
        v(h.fuelMinutes);
        v(h.candleLit);
        v(h.matchesStruck);
    }
    void settler(Settler& s) {
        v(s.state);
        v(s.x);
        v(s.z);
        v(s.yaw);
        v(s.waypoint);
        v(s.line);
        v(s.lineSeconds);
        v(s.briefMet);
        v(s.done);
    }
    void keyframe(Keyframe& k) {
        v(k.tick);
        v(k.step);
        v(k.lantern);
        v(k.playerX);
        v(k.playerZ);
        v(k.playerYaw);
        for (std::vector<uint8_t>& g : k.grime) v(g);
        list(k.debris, [this](Debris& d) { debris(d); });
        for (PlankState& p : k.planks) v(p);
        for (int32_t& b : k.windowBoards) v(b);
        v(k.roofPatched);
        v(k.chair);
        v(k.table);
        v(k.snow);
        list(k.items, [this](Item& it) { item(it); });
        hearth(k.hearth);
        v(k.woodpile);
        settler(k.settler);
    }
    void world(World& w) {
        v(w.tick);
        v(w.seed);
        v(w.player.x);
        v(w.player.z);
        v(w.player.yaw);
        v(w.player.pitch);
        v(w.tool);
        v(w.carry);
        v(w.carryIndex);
        v(w.workKind);
        v(w.workIndex);
        v(w.workSeconds);
        list(w.debris, [this](Debris& d) { debris(d); });
        for (PlankState& p : w.planks) v(p);
        for (int32_t& b : w.windowBoards) v(b);
        v(w.roofPatched);
        v(w.chair);
        v(w.table);
        v(w.snow);
        v(w.debrisHauled);
        for (std::vector<uint8_t>& t : w.grime.texels) v(t);
        list(w.items, [this](Item& it) { item(it); });
        hearth(w.hearth);
        v(w.wood.rounds);
        v(w.wood.roundOnBlock);
        v(w.wood.splitByBlock);
        v(w.wood.kindlingByBlock);
        v(w.wood.woodpile);
        v(w.lantern);
        v(w.horse.dirt);
        v(w.horse.hunger);
        v(w.horse.eatingSeconds);
        v(w.horse.brushedSeconds);
        v(w.horse.greeted);
        settler(w.settler);
        list(w.history, [this](Keyframe& k) { keyframe(k); });
        v(w.cleared);
        v(w.repaired);
        v(w.kindled);
        v(w.surveyed);
    }
};

// What a decoded world must look like before the rules may run on it.
bool plausible(const World& w, std::string* error) {
    auto fail = [error](const char* why) {
        if (error) *error = why;
        return false;
    };
    for (int s = 0; s < kSurfaceCount; ++s) {
        const SurfaceDef& d = surfaceDef(static_cast<Surface>(s));
        if (w.grime.texels[static_cast<size_t>(s)].size() != static_cast<size_t>(d.width * d.height))
            return fail("a grime surface has the wrong size");
    }
    if (w.carry == Carry::Debris && (w.carryIndex < 0 || static_cast<size_t>(w.carryIndex) >= w.debris.size()))
        return fail("carrying debris that does not exist");
    if (w.carry == Carry::Item && (w.carryIndex < 0 || static_cast<size_t>(w.carryIndex) >= w.items.size()))
        return fail("carrying an item that does not exist");
    if (w.carry == Carry::Firewood && (w.carryIndex < 0 || w.carryIndex > 2)) return fail("carrying unknown firewood");
    if (static_cast<int>(w.carry) < 0 || static_cast<int>(w.carry) > static_cast<int>(Carry::Hay))
        return fail("carrying something unknown");
    if (w.items.size() != newItems().size()) return fail("the wagon's load has the wrong number of things");
    if (static_cast<int>(w.tool) < 0 || static_cast<int>(w.tool) >= kToolCount) return fail("an unknown tool");
    return true;
}

blobsave::SlotFiles slotFiles(const std::string& slot) { return blobsave::slotFiles(slot, "kindling.save"); }

}  // namespace

std::vector<uint8_t> encodeSave(const World& w) {
    Writer payload;
    Fields<Writer> fields{payload};
    fields.world(const_cast<World&>(w));  // the Writer only reads
    return blobsave::seal(kFormat, payload.out);
}

bool decodeSave(const std::vector<uint8_t>& bytes, World& out, std::string* error) {
    auto fail = [error](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    const blobsave::Opened file = blobsave::open(kFormat, bytes);
    switch (file.status) {
        case blobsave::Status::Ok: break;
        case blobsave::Status::NotThisFormat: return fail("not a Kindling save");
        case blobsave::Status::UnknownVersion:
            return fail("saved by a different version of Kindling (format " + std::to_string(file.version) + ")");
        case blobsave::Status::WrongLength: return fail("the save is truncated or has extra bytes");
        case blobsave::Status::Damaged: return fail("the save is damaged (its checksum does not match)");
    }

    Reader r(file.payload, file.size);
    Fields<Reader> fields{r};
    World w;
    fields.world(w);
    if (!r.done()) return fail("the save's contents do not parse");
    if (!plausible(w, error)) return false;
    // What is still on the wagon sits where the wagon's load puts it now
    // (0.1.0 saves have the older, crowded layout).
    const std::vector<Item> load = newItems();
    for (size_t i = 0; i < w.items.size(); ++i)
        if (w.items[i].place == ItemPlace::Wagon) {
            w.items[i].pos = load[i].pos;
            w.items[i].yaw = load[i].yaw;
        }
    out = std::move(w);
    return true;
}

std::string savePath(const std::string& slot) { return slotFiles(slot).current; }
std::string previousSavePath(const std::string& slot) { return slotFiles(slot).previous; }

bool writeSave(const std::string& slot, const World& w, std::string* error) {
    const auto accepts = [](const std::vector<uint8_t>& bytes, std::string* why) {
        World check;
        return decodeSave(bytes, check, why);
    };
    // Never write a save this game could not read back; check what reached the
    // disk before it replaces anything (the new save is flushed to the disk
    // before the rename, Strata's default); keep what was there as the previous
    // save. A damaged save never replaces a good previous one: it is set aside
    // as kindling.save.damaged instead (never deleted, in case it can be mended).
    blobsave::WritePolicy policy;
    policy.checkBeforeWrite = true;
    policy.readBack = true;
    policy.keepDamaged = true;
    return blobsave::writeSlot(slotFiles(slot), encodeSave(w), accepts, policy, error);
}

LoadResult loadSave(const std::string& slot, World& out) {
    const blobsave::LoadResult r = blobsave::loadSlot(
        slotFiles(slot), [&out](const std::vector<uint8_t>& bytes, std::string* why) { return decodeSave(bytes, out, why); });
    LoadResult result;
    result.ok = r.ok;
    result.fromPrevious = r.fromPrevious;
    result.message = r.message;
    return result;
}

std::string defaultSlot() { return blobsave::defaultSlotDir("Kindling", "kindling"); }

}  // namespace kindling
