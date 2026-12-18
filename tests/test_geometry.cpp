// The render geometry, without an engine: triangles face outward, every part
// of the room builds, and picked triangles map back to the right targets.
#include <cmath>
#include <cstdlib>

#include "bridge/room.h"
#include "check.h"
#include "sim/layout.h"

using namespace kindling;
using namespace kindling::bridge;

namespace {

Vec3 at(const MeshData& m, uint32_t i) { return {m.positions[3 * i], m.positions[3 * i + 1], m.positions[3 * i + 2]}; }

// Every triangle of a box faces away from the box's centre.
bool facesOutward(const MeshData& m, Vec3 centre) {
    for (uint32_t t = 0; t < m.triangleCount(); ++t) {
        const Vec3 a = at(m, m.indices[3 * t]), b = at(m, m.indices[3 * t + 1]), c = at(m, m.indices[3 * t + 2]);
        const Vec3 u = b - a, v = c - a;
        const Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        const Vec3 mid = (a + b + c) * (1.0f / 3.0f);
        if (dot(n, mid - centre) <= 0) return false;
    }
    return true;
}

bool hasTag(const MeshData& m, TargetKind kind, int32_t index) {
    for (const TriTag& t : m.tags)
        if (t.kind == kind && t.index == index) return true;
    return false;
}

}  // namespace

int main() {
    {
        MeshData m;
        m.box({0, 0, 0}, {1, 2, 3}, {});
        CHECK(m.triangleCount() == 12);
        CHECK(facesOutward(m, {0.5f, 1, 1.5f}));
    }
    {
        MeshData m;
        m.logX(-1, 1, 0, 0, 0.2f, {}, {});
        CHECK(facesOutward(m, {0, 0, 0}));
        MeshData r;
        r.rod({0, 0, 0}, {0, 2, 0}, 0.3f, {});
        CHECK(facesOutward(r, {0, 1, 0}));
        MeshData e;
        e.ellipsoid({0, 0, 0}, {1, 0.5f, 1}, {});
        CHECK(facesOutward(e, {0, 0, 0}));
    }

    // Tags cover exactly the triangles added between beginTag and endTag.
    {
        MeshData m;
        m.box({0, 0, 0}, {1, 1, 1}, {});
        m.beginTag(TargetKind::Chair);
        m.box({2, 0, 0}, {3, 1, 1}, {});
        m.endTag();
        CHECK(m.tagOf(0).kind == TargetKind::None);
        CHECK(m.tagOf(12).kind == TargetKind::Chair);
        CHECK(m.tagOf(23).kind == TargetKind::Chair);

        MeshData both;
        both.box({0, 0, 0}, {1, 1, 1}, {});
        both.append(m);
        CHECK(both.tagOf(24).kind == TargetKind::Chair);  // shifted past the first box
        CHECK(both.indices[36] == 24u);  // rebased past the first box's 24 vertices
    }

    // Every part of the ruined room builds, and carries the targets the survey needs.
    const World w = newWorld(1881);
    for (int p = 0; p < static_cast<int>(Part::Count); ++p) {
        const MeshData m = buildPart(static_cast<Part>(p), w);
        CHECK(!m.empty());
        CHECK(m.positions.size() == m.colors.size());
        bool inRange = true;
        for (uint32_t i : m.indices) inRange = inRange && i < m.vertexCount();
        CHECK(inRange);
    }
    const MeshData floorMesh = buildPart(Part::Floor, w);
    for (int i = 0; i < 3; ++i) CHECK(hasTag(floorMesh, TargetKind::RottenPlank, i));
    const MeshData boardMesh = buildPart(Part::Boards, w);
    for (int i = 0; i < 4; ++i) CHECK(hasTag(boardMesh, TargetKind::WindowBoard, i));
    CHECK(hasTag(buildPart(Part::WallLeft, w), TargetKind::Wall, 1));
    CHECK(buildPart(Part::WallLeft, w).uvs.size() == buildPart(Part::WallLeft, w).vertexCount() * 2);
    CHECK(buildPart(Part::Boards, w).uvs.empty());
    CHECK(hasTag(buildPart(Part::Chimney, w), TargetKind::Firebox, -1));

    // Changes show up in the version key of the part they affect, and only there.
    World changed = w;
    changed.windowBoards[2] = 0;
    CHECK(partVersion(Part::Boards, changed) != partVersion(Part::Boards, w));
    CHECK(partVersion(Part::Floor, changed) == partVersion(Part::Floor, w));
    changed.planks[1] = PlankState::New;
    CHECK(partVersion(Part::Floor, changed) != partVersion(Part::Floor, w));
    CHECK(!hasTag(buildPart(Part::Boards, changed), TargetKind::WindowBoard, 2));

    // Snow disappears once shovelled out: the last scrap of a drift and none
    // at all have different versions, so the mesh is rebuilt (#18).
    World scrap = w;
    scrap.snow = 0.02f;
    changed.snow = 0;
    CHECK(buildPart(Part::Snow, changed).empty());
    CHECK(partVersion(Part::Snow, scrap) != partVersion(Part::Snow, changed));
    CHECK(partVersion(Part::Snow, scrap) != partVersion(Part::Snow, w));

    // Every tool but none has something to hold.
    for (int t = 1; t < kToolCount; ++t) CHECK(!buildTool(static_cast<Tool>(t)).empty());
    CHECK(buildTool(Tool::None).empty());

    // A board's pick capsule lies along it, on the floor, round its centre.
    Vec3 ca, cb;
    float cr;
    debrisCapsule(w.debris[0], ca, cb, cr);
    CHECK(std::fabs((ca.x + cb.x) / 2 - w.debris[0].pos.x) < 1e-4f && std::fabs((ca.z + cb.z) / 2 - w.debris[0].pos.z) < 1e-4f);
    CHECK(ca.y == w.debris[0].pos.y && cr > 0.1f);

    // Debris pieces are built round the origin and placed by their transform.
    float model[16];
    debrisTransform(w.debris[0], model);
    CHECK(model[12] == w.debris[0].pos.x && model[14] == w.debris[0].pos.z && model[15] == 1.0f);
    CHECK(std::fabs(model[0] * model[0] + model[2] * model[2] - 1.0f) < 1e-5f);
    CHECK(hasTag(buildDebris(w.debris[14], 14), TargetKind::Debris, 14));

    // ---- grime shows on the log walls (#41). A texel that counts as clean
    // shows the logs as built; one still to scrub is a pale, grey film over
    // them, far enough from the bare logs to see in a dim room, and it stays
    // that way until it counts as clean.
    {
        auto lum = [](const float c[3]) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; };
        auto shown = [](Surface s, uint8_t g, int x, int y, Rgb base, float out[3]) {
            uint8_t t[4];
            grimeTexel(s, g, x, y, t);
            out[0] = base.r * t[0] / 255.0f;
            out[1] = base.g * t[1] / 255.0f;
            out[2] = base.b * t[2] / 255.0f;
        };
        const Rgb log{0.33f, 0.20f, 0.10f};  // the log colour (room.cpp)
        const Rgb under{log.r / kWallScrubbed.r, log.g / kWallScrubbed.g, log.b / kWallScrubbed.b};
        for (Surface s : {Surface::BackWall, Surface::LeftWall, Surface::RightWall, Surface::FrontWall})
            for (int x = 0; x < 6; ++x) {
                float bare[3], barely[3], filthy[3];
                shown(s, 0, x, 3, under, bare);
                CHECK(std::fabs(bare[0] - log.r) < 0.005f && std::fabs(bare[1] - log.g) < 0.005f &&
                      std::fabs(bare[2] - log.b) < 0.005f);
                shown(s, kCleanThreshold, x, 3, under, bare);
                CHECK(std::fabs(bare[0] - log.r) < 0.005f);
                shown(s, kCleanThreshold + 1, x, 3, under, barely);
                shown(s, 230, x, 3, under, filthy);
                for (const float* d : {barely, filthy}) {
                    CHECK(lum(d) > 1.25f * lum(bare));                    // paler
                    CHECK(d[0] / d[2] < 0.7f * (bare[0] / bare[2]));     // and greyer
                }
            }
        // The floor and the chimney look as they did: swept boards are kFloorSwept, clean stones bare.
        uint8_t t[4];
        grimeTexel(Surface::Floor, 0, 5, 5, t);
        CHECK(std::abs(t[0] - static_cast<int>(255 * kFloorSwept.r + 0.5f)) <= 1 &&
              std::abs(t[2] - static_cast<int>(255 * kFloorSwept.b + 0.5f)) <= 1);
        grimeTexel(Surface::HearthFace, 0, 5, 5, t);
        CHECK(t[0] == 255 && t[1] == 255 && t[2] == 255);
        grimeTexel(Surface::HearthFace, 255, 5, 5, t);
        CHECK(t[0] == 56);
        // The walls are built under the scrubbed tint, brighter than the logs they show.
        const MeshData back = buildPart(Part::WallBack, newWorld(1));
        CHECK(!back.colors.empty() && back.colors[0] > log.r);
    }

    // ---- a hung sampler sits flat on the face of the wall, wherever on a log
    // the crosshair met it (#40). In the groove between two logs the point is
    // 0.1 m behind their faces; the frame (0.05 m deep behind its face, its
    // cloth 0.02 m in front) went there and sank into the logs above and below.
    {
        namespace L = kindling::layout;
        struct Hang {
            int32_t wall;
            Vec3 groove;
            float face;  // the wall's inside face along its normal axis
            Vec3 normal;
        };
        const Hang hangs[4] = {
            {0, {2.4f, 1.55f, L::kInnerZ0 - 0.1f}, L::kInnerZ0, {0, 0, 1}},
            {1, {L::kInnerX0 - 0.1f, 1.55f, 2.0f}, L::kInnerX0, {1, 0, 0}},
            {2, {L::kInnerX1 + 0.1f, 1.55f, 1.0f}, L::kInnerX1, {-1, 0, 0}},
            {3, {-2.0f, 1.55f, L::kInnerZ1 + 0.1f}, L::kInnerZ1, {0, 0, -1}},
        };
        const World fresh = newWorld(5);
        for (const Hang& h : hangs) {
            Aim aim;
            aim.kind = TargetKind::Wall;
            aim.index = h.wall;
            aim.point = h.groove;
            aim.distance = 0.8f;
            Pose pose;
            CHECK(placementFor(fresh, ItemKind::Sampler, aim, 0.26f, pose));
            const Vec3 at = hungPosition(ItemKind::Sampler, pose.pos, pose.yaw);
            const float depth = h.normal.x != 0 ? at.x : at.z, sign = h.normal.x + h.normal.z;
            CHECK(std::fabs((depth - h.face) * sign - kWallHangOut) < 1e-4f);  // out from the face, not in the groove
            CHECK(std::fabs(at.y - h.groove.y) < 1e-4f);
            // The frame's back (0.05 m behind its face, along its local -z) only just meets the logs.
            CHECK((depth - h.face) * sign - 0.05f > -0.02f);
            // And the transform puts it there for a placed sampler.
            Item it;
            it.kind = ItemKind::Sampler;
            it.place = ItemPlace::Placed;
            it.pos = pose.pos;
            it.yaw = pose.yaw;
            float m[16];
            itemTransform(it, m);
            CHECK(std::fabs(m[12] - at.x) < 1e-5f && std::fabs(m[13] - at.y) < 1e-5f && std::fabs(m[14] - at.z) < 1e-5f);
            // Its face (local +z, the third column) points into the room.
            CHECK(m[8] * h.normal.x + m[10] * h.normal.z > 0.999f);
        }
        // A 0.1.2 save keeps the point the crosshair met: it is drawn on the face too.
        CHECK(std::fabs(hungPosition(ItemKind::Sampler, {L::kInnerX1 + 0.07f, 1.8f, 0}, -1.5708f).x -
                        (L::kInnerX1 - kWallHangOut)) < 1e-5f);
        // Clear of the corners and the chimney breast, and above the mantel on the breast.
        CHECK(hungPosition(ItemKind::Sampler, {L::kInnerX1, 1.8f, L::kInnerZ1 - 0.1f}, -1.5708f).z <=
              L::kInnerZ1 - kWallHangHalfWidth + 1e-4f);
        CHECK(hungPosition(ItemKind::Sampler, {L::kBreastX1 + 0.1f, 1.8f, L::kInnerZ0}, 0).x >=
              L::kBreastX1 + kWallHangHalfWidth - 1e-4f);
        const Vec3 breast = hungPosition(ItemKind::Sampler, {-0.7f, 1.6f, L::kBreastFront + 0.03f}, 0);
        CHECK(breast.z >= L::kBreastFront + 0.08f + kWallHangOut - 1e-4f);
        CHECK(breast.y - 0.36f > L::kMantelY + 0.32f);
        // Nothing else moves.
        const Vec3 rug{1.0f, L::kFloorY, 0.5f};
        const Vec3 same = hungPosition(ItemKind::Rug, rug, 0.3f);
        CHECK(same.x == rug.x && same.y == rug.y && same.z == rug.z);
    }

    // ---- the other primitives face outward too; a disc faces up.
    {
        MeshData lz;
        lz.logZ(-1, 1, 0.5f, 0.2f, 0.15f, {}, {});
        CHECK(lz.triangleCount() == 4u * 12u);  // a side of 2 per segment, and two caps of 1 per segment
        CHECK(facesOutward(lz, {0.2f, 0.5f, 0}));
        MeshData cn;
        cn.cone({0, 0, 0}, 0.3f, 0.6f, {}, {});
        CHECK(cn.triangleCount() == 10u);
        CHECK(facesOutward(cn, {0, 0.1f, 0}));
        MeshData fr;
        fr.frustum({0, 0, 0}, {0.3f, 1.0f, 0.2f}, 0.25f, 0.08f, {});
        CHECK(facesOutward(fr, {0.15f, 0.5f, 0.1f}));
        MeshData tb;
        tb.tube({{0, 0, 0}, {0, 0, 0.5f}, {0, 0, 1.0f}}, 0.1f, {});
        CHECK(facesOutward(tb, {0, 0, 0.5f}));
        MeshData none;
        none.tube(std::vector<Vec3>{Vec3{0, 0, 0}}, 0.1f, {});
        CHECK(none.empty());  // a path of one point is no tube
        MeshData dc;
        dc.disc({0.4f, 0.01f, -0.2f}, 1.0f, 0.5f, {});
        CHECK(dc.triangleCount() == 28u);
        bool up = true;
        for (uint32_t t = 0; t < dc.triangleCount(); ++t) {
            const Vec3 a = at(dc, dc.indices[3 * t]), b = at(dc, dc.indices[3 * t + 1]), c = at(dc, dc.indices[3 * t + 2]);
            const Vec3 u = b - a, v = c - a;
            up = up && u.z * v.x - u.x * v.z > 0;  // the normal's y
        }
        CHECK(up);
    }

    // ---- vary: the same key gives the same colour, within `amount` of the
    // original, never above 1; no amount, no change.
    {
        const Rgb base{0.5f, 0.4f, 0.3f};
        bool same = true, within = true, differs = false;
        for (uint32_t key = 0; key < 64; ++key) {
            const Rgb a = vary(base, key), b = vary(base, key);
            same = same && a.r == b.r && a.g == b.g && a.b == b.b;
            const float f = a.r / base.r;
            within = within && f >= 0.88f - 1e-5f && f <= 1.12f + 1e-5f && std::fabs(a.g / base.g - f) < 1e-5f &&
                     std::fabs(a.b / base.b - f) < 1e-5f;
            differs = differs || std::fabs(f - 1.0f) > 0.01f;
        }
        CHECK(same && within && differs);
        const Rgb flat = vary(base, 7, 0.0f);
        CHECK(flat.r == base.r && flat.g == base.g && flat.b == base.b);
        bool capped = true;
        for (uint32_t key = 0; key < 64; ++key) {
            const Rgb w1 = vary({1, 1, 1}, key, 0.5f);
            capped = capped && w1.r <= 1.0f && w1.g <= 1.0f && w1.b <= 1.0f;
        }
        CHECK(capped);
    }

    // ---- which parts carry a grime texture, and only those get uvs, all on the texture.
    {
        Surface s{};
        CHECK(partSurface(Part::Floor, s) && s == Surface::Floor);
        CHECK(partSurface(Part::WallBack, s) && s == Surface::BackWall);
        CHECK(partSurface(Part::WallLeft, s) && s == Surface::LeftWall);
        CHECK(partSurface(Part::WallRight, s) && s == Surface::RightWall);
        CHECK(partSurface(Part::WallFront, s) && s == Surface::FrontWall);
        CHECK(partSurface(Part::Chimney, s) && s == Surface::HearthFace);
        int textured = 0;
        for (int p = 0; p < static_cast<int>(Part::Count); ++p) {
            const bool has = partSurface(static_cast<Part>(p), s);
            if (has) ++textured;
            const MeshData m = buildPart(static_cast<Part>(p), w);
            CHECK(m.wantUv == has);
            CHECK(m.uvs.size() == (has ? m.vertexCount() * 2 : 0u));
            bool onTexture = true;
            for (float uv : m.uvs) onTexture = onTexture && uv >= 0.0f && uv <= 1.0f;
            CHECK(onTexture);
        }
        CHECK(textured == 6);
    }

    // ---- figures: placed at (x, z), turned by the player's yaw (0 faces -z,
    // positive toward +x), and lowered into a seat.
    {
        float m[16];
        figureTransform(1.5f, -2.0f, 0.0f, false, m);
        CHECK(m[0] == 1.0f && m[5] == 1.0f && m[10] == 1.0f && m[15] == 1.0f);
        CHECK(m[12] == 1.5f && m[13] == 0.0f && m[14] == -2.0f);
        figureTransform(1.5f, -2.0f, 1.5707963f, false, m);
        // The figure's own forward (local -z) now points along +x.
        CHECK(std::fabs(-m[8] - 1.0f) < 1e-5f && std::fabs(m[10]) < 1e-5f);
        figureTransform(1.5f, -2.0f, 0.4f, true, m);
        CHECK(m[13] < -0.3f && m[13] > -0.6f);  // lowered, not sunk through the floor
        CHECK(m[12] == 1.5f && m[14] == -2.0f && m[5] == 1.0f);
    }

    // ---- the mare's parts: at her stall plus the pivot, with a rotation that
    // keeps her shape (orthonormal, no mirror), and no turn at zero angles.
    {
        namespace L = kindling::layout;
        float m[16];
        horsePartTransform(kHorseHeadPivot, 0, 0, 0, m);
        const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
        bool identity = true;
        for (int i = 0; i < 12; ++i) identity = identity && std::fabs(m[i] - id[i]) < 1e-6f;
        CHECK(identity);
        CHECK(std::fabs(m[12] - (L::kHorse.x + kHorseHeadPivot.x)) < 1e-5f && std::fabs(m[13] - kHorseHeadPivot.y) < 1e-5f &&
              std::fabs(m[14] - (L::kHorse.z + kHorseHeadPivot.z)) < 1e-5f && m[15] == 1.0f);
        // A turn of the head alone is a turn about y.
        horsePartTransform(kHorseHeadPivot, 0.5f, 0, 0, m);
        CHECK(std::fabs(m[0] - std::cos(0.5f)) < 1e-5f && std::fabs(m[2] + std::sin(0.5f)) < 1e-5f && m[5] == 1.0f);
        // A nod alone is a turn about x.
        horsePartTransform(kHorseHeadPivot, 0, 0.3f, 0, m);
        CHECK(m[0] == 1.0f && std::fabs(m[5] - std::cos(0.3f)) < 1e-5f && std::fabs(m[6] - std::sin(0.3f)) < 1e-5f);
        horsePartTransform(kHorseTailPivot, 0.7f, -0.4f, 0.25f, m);
        auto col = [&](int c) { return Vec3{m[4 * c], m[4 * c + 1], m[4 * c + 2]}; };
        const Vec3 c0 = col(0), c1 = col(1), c2 = col(2);
        CHECK(std::fabs(dot(c0, c0) - 1) < 1e-5f && std::fabs(dot(c1, c1) - 1) < 1e-5f && std::fabs(dot(c2, c2) - 1) < 1e-5f);
        CHECK(std::fabs(dot(c0, c1)) < 1e-5f && std::fabs(dot(c0, c2)) < 1e-5f && std::fabs(dot(c1, c2)) < 1e-5f);
        const Vec3 x01{c0.y * c1.z - c0.z * c1.y, c0.z * c1.x - c0.x * c1.z, c0.x * c1.y - c0.y * c1.x};
        CHECK(dot(x01, c2) > 0.999f);  // right-handed
        CHECK(std::fabs(m[12] - (L::kHorse.x + kHorseTailPivot.x)) < 1e-5f &&
              std::fabs(m[14] - (L::kHorse.z + kHorseTailPivot.z)) < 1e-5f);
    }

    // ---- every item builds, whole and tagged as that item; the rug's and the
    // basket's meshes lie within their placement outlines.
    {
        for (int k = 0; k < static_cast<int>(ItemKind::Count); ++k) {
            Item it;
            it.kind = static_cast<ItemKind>(k);
            const MeshData m = buildItem(it, 3 + k);
            CHECK(!m.empty());
            bool inRange = true;
            for (uint32_t i : m.indices) inRange = inRange && i < m.vertexCount();
            CHECK(inRange);
            bool tagged = true;
            for (uint32_t t = 0; t < m.triangleCount(); ++t) {
                const TriTag tag = m.tagOf(t);
                tagged = tagged && tag.kind == TargetKind::Item && tag.index == 3 + k;
            }
            CHECK(tagged);
        }
        auto extent = [](const MeshData& m, float& hx, float& hz) {
            hx = hz = 0;
            for (uint32_t i = 0; i < m.vertexCount(); ++i) {
                hx = std::fmax(hx, std::fabs(m.positions[3 * i]));
                hz = std::fmax(hz, std::fabs(m.positions[3 * i + 2]));
            }
        };
        for (ItemKind kind : {ItemKind::Rug, ItemKind::Basket}) {
            Item it;
            it.kind = kind;
            float fx, fz, mx, mz;
            itemFootprint(kind, fx, fz);
            extent(buildItem(it, 0), mx, mz);
            CHECK(mx <= fx + 1e-4f && mz <= fz + 1e-4f);
            CHECK(mx > 0.9f * fx && mz > 0.9f * fz);  // and fill them
        }
        float fx, fz;
        itemFootprint(ItemKind::Candle, fx, fz);
        CHECK(fx > 0 && fz > 0);
    }

    // ---- people stand on their feet at a person's height; the mare stands on
    // her hooves, her parts tagged so she can be picked, and a dusty coat is
    // another colour than a groomed one.
    {
        auto yRange = [](const MeshData& m, float& lo, float& hi) {
            lo = 1e9f;
            hi = -1e9f;
            for (uint32_t i = 0; i < m.vertexCount(); ++i) {
                lo = std::fmin(lo, m.positions[3 * i + 1]);
                hi = std::fmax(hi, m.positions[3 * i + 1]);
            }
        };
        for (const MeshData& person : {buildSettler(), buildHomesteader()}) {
            float lo, hi;
            yRange(person, lo, hi);
            CHECK(std::fabs(lo) < 0.01f);
            CHECK(hi > 1.5f && hi < 2.0f);
        }
        const MeshData body = buildHorseBody(0.0f), dusty = buildHorseBody(1.0f);
        float lo, hi;
        yRange(body, lo, hi);
        CHECK(std::fabs(lo) < 0.02f && hi > 1.4f);  // the hooves are tipped a little, so their rims dip below 0
        CHECK(body.vertexCount() == dusty.vertexCount() && body.colors != dusty.colors);
        CHECK(buildHorseHead(0.0f).colors != buildHorseHead(1.0f).colors);
        for (const MeshData& part : {body, buildHorseHead(0.5f), buildHorseTail()}) {
            CHECK(!part.empty());
            bool horse = true;
            for (uint32_t t = 0; t < part.triangleCount(); ++t) horse = horse && part.tagOf(t).kind == TargetKind::Horse;
            CHECK(horse);
        }
        // The flames rise from the andirons; the candle's from its wick.
        for (const MeshData& flame : {buildFlames(), buildCandleFlame()}) {
            float flo, fhi;
            yRange(flame, flo, fhi);
            CHECK(!flame.empty() && flo >= 0.0f && fhi > flo);
        }
    }

    TEST_MAIN_END();
}
