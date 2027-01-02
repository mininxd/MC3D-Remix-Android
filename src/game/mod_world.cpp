#include "game/mod_world.h"
#include "game/mod_media.h"
#include "game/mod_cars.h"

#include <algorithm>
#include <charconv>
#include <memory>
#include <cstdlib>
#include <string_view>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "d3d/gpu_frame.h"
#include "game/aspect_fix.h"
#include "game/d3d_guest_sync.h"
#include "game/guest_mem_safe.h"
#include "game/mod_log.h"
#include "game/mod_scale.h"
#include "game/mod_sdk.h"
#include "game/touch_context.h"
#include "gpu/state.h"
#include "kernel/kernel.h"

namespace d3d {
bool SubmitModTriangles(gpu::State& state, const void* vertices, uint32_t bytes, const uint16_t* indices, uint32_t count);
gpu::State& State();
}  // namespace d3d

// MC3 recompiled native mesh/model/shader/stream symbols (default.xbe).
extern "C" {
void sub_001B3B90(X86Context& ctx, uint8_t* base);  // rage::sysMemAllocator::Allocate (cdecl, 1 arg)
void sub_001B3C00(X86Context& ctx, uint8_t* base);  // rage::sysMemAllocator::Free (cdecl, 1 arg)
void sub_001A2280(X86Context& ctx, uint8_t* base);  // fiStream::Open(path, bool read_only) (cdecl, 2 args)
void sub_001A23A0(X86Context& ctx, uint8_t* base);  // fiStream::Read(buf, size) (__thiscall, ret 8)
void sub_001A2630(X86Context& ctx, uint8_t* base);  // fiStream::Close() (__thiscall, ret)
void sub_0020EE80(X86Context& ctx, uint8_t* base);  // datBaseTokenizer::Init(fiStream*) (__thiscall, ret 4)
void sub_000DEB40(X86Context& ctx, uint8_t* base);  // mshFile::mshFile(bool) (__thiscall, ret 4)
void sub_000DEBC0(X86Context& ctx, uint8_t* base);  // mshFile::~mshFile() (__thiscall, ret)
void sub_0032C0B0(X86Context& ctx, uint8_t* base);  // mshFile::Load(tok*, is_bin, ver) (__thiscall, ret 0xC)
void sub_000DE6C0(X86Context& ctx, uint8_t* base);  // modModel::CreateFromMsh(msh*, flag, aux) (__thiscall, ret 0xC)
void sub_000DE6A0(X86Context& ctx, uint8_t* base);  // modModel::ScalarDtor(flags) (__thiscall, ret 4)
void sub_000E8900(X86Context& ctx, uint8_t* base);  // modShader::modShader() (__thiscall, ret)
void sub_000E32A0(X86Context& ctx, uint8_t* base);  // gfxPipeline::SetWorldMatrix(mat*) (cdecl, 1 arg)
void sub_000DD550(X86Context& ctx, uint8_t* base);  // modModel::Draw(sc*, unk, bucket, arg4, lod) (__thiscall, ret 0x14)
void sub_00036F60(X86Context& ctx, uint8_t* base);  // fxParticles::Emit(count, pos*, baseVel*, velSpread*, col1*, col2*, life, groundY, scale) (cdecl)
}

namespace game {
namespace mods {
namespace world {

namespace {

constexpr uint32_t kFakeRetAddr       = 0x00DEAD01u;
constexpr uint32_t kDatAsciiTokVtbl   = 0x0046D868u;
constexpr uint32_t kDatBinTokVtbl     = 0x0044B508u;
constexpr uint32_t kModModelVtbl      = 0x0045368Cu;
constexpr uint32_t kNoneTexGlobalAddr = 0x005078D0u;
constexpr uint32_t kCityIdPtrGlobal   = 0x0053F2E0u;
constexpr uint32_t kMaxBuckets        = 32u;

struct MaterialDef {
    float ka[3]{0.22f, 0.22f, 0.24f};
    float kd[3]{0.88f, 0.90f, 0.94f};
    float ks[3]{0.85f, 0.85f, 0.90f};
    float power = 96.0f;
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
struct Vertex { Vec3 position, normal; };
struct TexturedVertex { Vertex vertex; float u, v; };
static_assert(sizeof(TexturedVertex) == 32);
static_assert(sizeof(Vertex) == 24);
struct Batch {
    int material;
    std::vector<Vertex> vertices;
    std::vector<uint16_t> indices;
    std::vector<TexturedVertex> textured;
};
using Geometry = std::vector<Batch>;

struct MeshEntry {
    std::shared_ptr<const Geometry> geometry;
    uint32_t id = 0;
    std::string mod_dir;
    std::string host_mesh_path;
    std::string virtual_rel_path;
    std::vector<MaterialDef> materials;
    MeshGroundPoint ground_point{};
    bool has_ground_point = false;
    float radius = 1.0f;
    uint32_t guest_model_va = 0;
    bool guest_attempted = false;
    bool guest_ok = false;
};

struct MeshInstance {
    uint32_t id = 0;
    uint32_t mesh_id = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    Scale3 scale;
    float spin_speed = 0.0f;
    float bob_amp = 0.0f;
    float yaw = 0.0f;
    int32_t city_id = -1;
    bool visible = true;
};

std::mutex g_mu;
std::unordered_map<uint32_t, MeshEntry> g_meshes;
std::unordered_map<std::string, uint32_t> g_path_to_id;
std::vector<MeshInstance> g_instances;
std::vector<uint32_t> g_pending_free_models;
uint32_t g_next_mesh_id = 1;
uint32_t g_next_inst_id = 1;
std::atomic<uint32_t> g_visible_count{0};

// Guest scratch objects initialized once on render thread.
struct GuestRenderCtx {
    bool initialized = false;
    bool failed = false;
    uint32_t world_mtx_va = 0;     // 64 bytes
    uint32_t shader_ctn_va = 0;    // 8 bytes: { count_or_0, ptr_array_va }
    uint32_t shader_ptrs_va = 0;   // kMaxBuckets * 4 bytes
    uint32_t fx_scratch_va = 0;    // guest storage for particle parameters
    std::array<uint32_t, kMaxBuckets> shader_va{};
    uint32_t last_none_tex = 0;
};
GuestRenderCtx g_guest;

std::string ToLowerAscii(std::string s) {
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string Trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

uint64_t Fnv1a64(const std::string& s) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

struct Vec2 {
    float u = 0.0f, v = 0.0f;
};

Vec3 NormalizeVec3(Vec3 v) {
    const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (len2 <= 1e-12f) return {0.0f, 1.0f, 0.0f};
    const float inv = 1.0f / std::sqrt(len2);
    return {v.x * inv, v.y * inv, v.z * inv};
}

Vec3 FaceNormal(const Vec3& p0, const Vec3& p1, const Vec3& p2) {
    const Vec3 a{p1.x - p0.x, p1.y - p0.y, p1.z - p0.z};
    const Vec3 b{p2.x - p0.x, p2.y - p0.y, p2.z - p0.z};
    return NormalizeVec3({
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    });
}

int ResolveObjIdx(int raw, size_t count) {
    if (raw > 0) return raw - 1;
    if (raw < 0) return static_cast<int>(count) + raw;
    return -1;
}

std::unordered_map<std::string, MaterialDef> ParseMtlFile(const std::filesystem::path& mtl_path) {
    std::unordered_map<std::string, MaterialDef> out;
    std::ifstream f(mtl_path);
    if (!f.is_open()) return out;

    std::string line;
    std::string cur;
    while (std::getline(f, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream iss(t);
        std::string cmd;
        iss >> cmd;
        if (cmd == "newmtl") {
            std::string name;
            std::getline(iss, name);
            cur = Trim(name);
            if (!cur.empty()) out.emplace(cur, MaterialDef{});
        } else if (!cur.empty()) {
            MaterialDef& m = out[cur];
            if (cmd == "Ka") {
                iss >> m.ka[0] >> m.ka[1] >> m.ka[2];
            } else if (cmd == "Kd") {
                iss >> m.kd[0] >> m.kd[1] >> m.kd[2];
            } else if (cmd == "Ks") {
                iss >> m.ks[0] >> m.ks[1] >> m.ks[2];
            } else if (cmd == "Ns") {
                float ns = 64.0f;
                if (iss >> ns) m.power = std::clamp(ns, 4.0f, 512.0f);
            }
        }
    }
    return out;
}

// Converts Wavefront .obj (+ .mtl) into MC3 native ASCII version 1.10 .mesh on disk.
bool ConvertObjToMc3Mesh(const std::filesystem::path& obj_path,
                         const std::filesystem::path& mesh_out_path) {
    std::ifstream in(obj_path);
    if (!in.is_open()) return false;

    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;
    std::unordered_map<std::string, MaterialDef> mtl_lib;

    struct TriCorner {
        int vi = -1, ti = -1, ni = -1;
    };
    struct Tri {
        TriCorner c[3];
    };
    std::vector<std::string> mat_order;
    std::unordered_map<std::string, std::vector<Tri>> mat_tris;
    std::string cur_mtl = "default";

    auto ensure_mat = [&](const std::string& name) {
        if (mat_tris.find(name) == mat_tris.end()) {
            mat_order.push_back(name);
            mat_tris.emplace(name, std::vector<Tri>{});
        }
    };

    std::string line;
    while (std::getline(in, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream iss(t);
        std::string cmd;
        iss >> cmd;
        if (cmd == "v") {
            Vec3 p{};
            if (iss >> p.x >> p.y >> p.z) positions.push_back(p);
        } else if (cmd == "vn") {
            Vec3 n{};
            if (iss >> n.x >> n.y >> n.z) normals.push_back(NormalizeVec3(n));
        } else if (cmd == "vt") {
            Vec2 uv{};
            if (iss >> uv.u >> uv.v) {
                uv.v = 1.0f - uv.v;
                uvs.push_back(uv);
            }
        } else if (cmd == "mtllib") {
            std::string rel;
            std::getline(iss, rel);
            rel = Trim(rel);
            if (!rel.empty()) {
                auto parsed = ParseMtlFile(obj_path.parent_path() / rel);
                for (auto& kv : parsed) mtl_lib[kv.first] = kv.second;
            }
        } else if (cmd == "usemtl") {
            std::string name;
            std::getline(iss, name);
            name = Trim(name);
            if (!name.empty()) cur_mtl = name;
        } else if (cmd == "f") {
            std::vector<TriCorner> corners;
            std::string tok;
            while (iss >> tok) {
                TriCorner tc{};
                const size_t s1 = tok.find('/');
                if (s1 == std::string::npos) {
                    tc.vi = ResolveObjIdx(std::atoi(tok.c_str()), positions.size());
                } else {
                    tc.vi = ResolveObjIdx(std::atoi(tok.substr(0, s1).c_str()), positions.size());
                    const size_t s2 = tok.find('/', s1 + 1);
                    if (s2 == std::string::npos) {
                        const std::string uv_s = tok.substr(s1 + 1);
                        if (!uv_s.empty()) tc.ti = ResolveObjIdx(std::atoi(uv_s.c_str()), uvs.size());
                    } else {
                        const std::string uv_s = tok.substr(s1 + 1, s2 - s1 - 1);
                        const std::string nm_s = tok.substr(s2 + 1);
                        if (!uv_s.empty()) tc.ti = ResolveObjIdx(std::atoi(uv_s.c_str()), uvs.size());
                        if (!nm_s.empty()) tc.ni = ResolveObjIdx(std::atoi(nm_s.c_str()), normals.size());
                    }
                }
                if (tc.vi >= 0 && static_cast<size_t>(tc.vi) < positions.size()) {
                    corners.push_back(tc);
                }
            }
            if (corners.size() >= 3) {
                ensure_mat(cur_mtl);
                auto& list = mat_tris[cur_mtl];
                for (size_t k = 1; k + 1 < corners.size(); ++k) {
                    list.push_back(Tri{{corners[0], corners[k], corners[k + 1]}});
                }
            }
        }
    }

    if (positions.empty() || mat_order.empty()) return false;

    std::vector<Vec3> out_verts = positions;
    std::vector<Vec3> out_norms = normals;
    std::vector<Vec2> out_uvs;
    out_uvs.push_back({0.0f, 0.0f});
    out_uvs.insert(out_uvs.end(), uvs.begin(), uvs.end());

    struct PacketData {
        std::vector<std::array<uint32_t, 3>> adjs;  // {v, n, t1}
        std::vector<std::array<uint32_t, 3>> tris;
    };
    struct MtlOut {
        MaterialDef props;
        std::vector<PacketData> packets;
        uint32_t total_tris = 0;
    };
    std::vector<MtlOut> blocks;
    constexpr size_t kMaxAdjPerPacket = 30000u;
    uint32_t total_adjs = 0;
    uint32_t total_tris = 0;

    for (const auto& mname : mat_order) {
        const auto& src_tris = mat_tris[mname];
        if (src_tris.empty()) continue;

        MtlOut block;
        if (auto it = mtl_lib.find(mname); it != mtl_lib.end()) block.props = it->second;

        PacketData pkt;
        std::unordered_map<uint64_t, uint32_t> adj_dedup;

        for (const auto& tri : src_tris) {
            if (pkt.adjs.size() + 3 > kMaxAdjPerPacket && !pkt.tris.empty()) {
                total_adjs += static_cast<uint32_t>(pkt.adjs.size());
                block.packets.push_back(std::move(pkt));
                pkt = PacketData{};
                adj_dedup.clear();
            }

            uint32_t fallback_n = 0;
            bool need_face_n = false;
            for (int k = 0; k < 3; ++k) {
                if (tri.c[k].ni < 0 || static_cast<size_t>(tri.c[k].ni) >= out_norms.size()) {
                    need_face_n = true;
                }
            }
            if (need_face_n) {
                fallback_n = static_cast<uint32_t>(out_norms.size());
                out_norms.push_back(FaceNormal(out_verts[tri.c[0].vi],
                                               out_verts[tri.c[1].vi],
                                               out_verts[tri.c[2].vi]));
            }

            std::array<uint32_t, 3> fidx{};
            for (int k = 0; k < 3; ++k) {
                const uint32_t pv = static_cast<uint32_t>(tri.c[k].vi);
                const uint32_t pn = (tri.c[k].ni >= 0 && static_cast<size_t>(tri.c[k].ni) < normals.size())
                                        ? static_cast<uint32_t>(tri.c[k].ni)
                                        : fallback_n;
                const uint32_t pt = (tri.c[k].ti >= 0 && static_cast<size_t>(tri.c[k].ti) < uvs.size())
                                        ? static_cast<uint32_t>(tri.c[k].ti + 1)
                                        : 0u;
                const uint64_t key = (static_cast<uint64_t>(pv) << 42) |
                                     (static_cast<uint64_t>(pn) << 21) |
                                     static_cast<uint64_t>(pt);
                auto [it, inserted] = adj_dedup.emplace(key, static_cast<uint32_t>(pkt.adjs.size()));
                if (inserted) pkt.adjs.push_back({pv, pn, pt});
                fidx[k] = it->second;
            }
            pkt.tris.push_back(fidx);
            block.total_tris++;
            total_tris++;
        }
        if (!pkt.tris.empty()) {
            total_adjs += static_cast<uint32_t>(pkt.adjs.size());
            block.packets.push_back(std::move(pkt));
        }
        if (!block.packets.empty()) blocks.push_back(std::move(block));
    }

    if (blocks.empty()) return false;

    std::error_code ec;
    std::filesystem::create_directories(mesh_out_path.parent_path(), ec);
    FILE* fp = std::fopen(mesh_out_path.c_str(), "wb");
    if (!fp) return false;

    std::fprintf(fp,
                 "version: 1.10\nverts: %zu\nnormals: %zu\ncolors: 0\n"
                 "tex1s: %zu\ntex2s: 0\ntangents: 0\nmaterials: %zu\n"
                 "adjuncts: %u\nprimitives: %u\nmatrices: 0\nreskins: 0\n",
                 out_verts.size(), out_norms.size(), out_uvs.size(), blocks.size(),
                 total_adjs, total_tris);
    for (const auto& v : out_verts) {
        std::fprintf(fp, "v %.6f %.6f %.6f\n", v.x, v.y, v.z);
    }
    for (const auto& n : out_norms) {
        std::fprintf(fp, "n %.6f %.6f %.6f\n", n.x, n.y, n.z);
    }
    for (const auto& uv : out_uvs) {
        std::fprintf(fp, "t1 %.6f %.6f\n", uv.u, uv.v);
    }

    for (size_t i = 0; i < blocks.size(); ++i) {
        const auto& b = blocks[i];
        std::fprintf(fp,
                     "mtl #%zu {\n\tpackets: %zu\n\tprimitives: %u\n\ttextures: 0\n\tillum: ambient\n"
                     "\tambient: %.6f %.6f %.6f\n\tdiffuse: %.6f %.6f %.6f\n"
                     "\tspecular: %.6f %.6f %.6f\n\tattributes: 0\n}\n",
                     i, b.packets.size(), b.total_tris,
                     b.props.ka[0], b.props.ka[1], b.props.ka[2],
                     b.props.kd[0], b.props.kd[1], b.props.kd[2],
                     b.props.ks[0], b.props.ks[1], b.props.ks[2]);
    }
    for (const auto& b : blocks) {
        for (const auto& pkt : b.packets) {
            std::fprintf(fp, "packet %zu %zu 0 {\n", pkt.adjs.size(), pkt.tris.size());
            for (const auto& a : pkt.adjs) {
                std::fprintf(fp, "\tadj %u %u %u 0 0 0\n", a[0], a[1], a[2]);
            }
            for (const auto& tr : pkt.tris) {
                std::fprintf(fp, "\ttri %u %u %u\n", tr[0], tr[1], tr[2]);
            }
            std::fprintf(fp, "\tmtx\n}\n");
        }
    }
    std::fclose(fp);
    return true;
}

// Parses bounding radius and material colors from an ASCII version: 1.10 .mesh file.
bool ParseMeshMetadata(const std::filesystem::path& mesh_path,
                       std::vector<MaterialDef>& out_mats,
                       float& out_radius,
                       MeshGroundPoint& out_ground_point,
                       bool& out_has_ground_point) {
    out_mats.clear();
    out_radius = 1.0f;
    out_ground_point = {};
    out_has_ground_point = false;

    std::ifstream in(mesh_path, std::ios::binary);
    if (!in.is_open()) return false;

    std::string header;
    std::getline(in, header);
    header = Trim(header);
    if (header.rfind("version:", 0) != 0) return false;

    // Binary MC3 .mesh (version: 2.00 / 2.1x): let MC3 load geometry, provide metallic default material.
    if (header.find("1.10") == std::string::npos) {
        out_mats.push_back(MaterialDef{});
        return true;
    }

    float max_r2 = 0.0f;
    bool in_mtl = false;
    MaterialDef cur{};
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = Trim(line);
        if (t.empty()) continue;
        if (t.rfind("v ", 0) == 0) {
            float x = 0, y = 0, z = 0;
            if (std::sscanf(t.c_str() + 2, "%f %f %f", &x, &y, &z) == 3) {
                if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
                    const float r2 = x * x + y * y + z * z;
                    if (r2 > max_r2) max_r2 = r2;
                    if (!out_has_ground_point || y < out_ground_point.y) {
                        out_ground_point = {x, y, z};
                        out_has_ground_point = true;
                    }
                }
            }
        } else if (t.rfind("mtl ", 0) == 0) {
            in_mtl = true;
            cur = MaterialDef{};
        } else if (in_mtl) {
            if (t == "}") {
                out_mats.push_back(cur);
                in_mtl = false;
            } else if (t.rfind("ambient:", 0) == 0) {
                std::sscanf(t.c_str() + 8, "%f %f %f", &cur.ka[0], &cur.ka[1], &cur.ka[2]);
            } else if (t.rfind("diffuse:", 0) == 0) {
                std::sscanf(t.c_str() + 8, "%f %f %f", &cur.kd[0], &cur.kd[1], &cur.kd[2]);
            } else if (t.rfind("specular:", 0) == 0) {
                std::sscanf(t.c_str() + 9, "%f %f %f", &cur.ks[0], &cur.ks[1], &cur.ks[2]);
            }
        } else if (t.rfind("packet ", 0) == 0) {
            break;
        }
    }
    if (out_mats.empty()) out_mats.push_back(MaterialDef{});
    out_radius = (max_r2 > 0.0f) ? std::sqrt(max_r2) : 1.0f;
    return true;
}

uint32_t GuestAlloc(X86Context& ctx, uint8_t* base, uint32_t bytes) {
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, bytes);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_001B3B90(ctx, base);
    ctx.esp += 4u;  // cdecl cleanup
    return ctx.eax;
}

void GuestFree(X86Context& ctx, uint8_t* base, uint32_t va) {
    if (!va) return;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, va);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_001B3C00(ctx, base);
    ctx.esp += 4u;  // cdecl cleanup
}

uint32_t GuestOpenStream(X86Context& ctx, uint8_t* base, const std::string& xbox_path) {
    const uint32_t p_va = GuestAlloc(ctx, base, static_cast<uint32_t>(xbox_path.size() + 1u));
    if (!p_va) return 0u;
    std::memcpy(kernel::HostPtr(p_va), xbox_path.c_str(), xbox_path.size() + 1u);

    ctx.esp -= 4u;
    kernel::W32(ctx.esp, 1u);  // read_only = true
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, p_va);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_001A2280(ctx, base);
    ctx.esp += 8u;  // cdecl 2 args

    const uint32_t stream_va = ctx.eax;
    GuestFree(ctx, base, p_va);
    return stream_va;
}

uint32_t GuestReadStream(X86Context& ctx, uint8_t* base, uint32_t stream_va, uint32_t buf_va, uint32_t bytes) {
    ctx.ecx = stream_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, bytes);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, buf_va);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_001A23A0(ctx, base);  // __thiscall ret 8
    return ctx.eax;
}

void GuestCloseStream(X86Context& ctx, uint8_t* base, uint32_t stream_va) {
    if (!stream_va) return;
    ctx.ecx = stream_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_001A2630(ctx, base);  // __thiscall ret
}

void GuestFreeModel(X86Context& ctx, uint8_t* base, uint32_t model_va) {
    if (!model_va) return;
    ctx.ecx = model_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, 1u);  // free block flag
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_000DE6A0(ctx, base);  // __thiscall ret 4
}

bool EnsureGuestRendererCtx(X86Context& ctx, uint8_t* base) {
    const uint32_t none_tex = safe_mem::Read32(kNoneTexGlobalAddr, 0u);
    if (!none_tex) return false;

    if (g_guest.initialized) {
        if (g_guest.last_none_tex != none_tex) {
            for (uint32_t i = 0; i < kMaxBuckets; ++i) {
                if (g_guest.shader_va[i]) kernel::W32(g_guest.shader_va[i] + 0x08u, none_tex);
            }
            g_guest.last_none_tex = none_tex;
        }
        return true;
    }
    if (g_guest.failed) return false;

    g_guest.world_mtx_va = GuestAlloc(ctx, base, 64u);
    g_guest.shader_ctn_va = GuestAlloc(ctx, base, 8u);
    g_guest.shader_ptrs_va = GuestAlloc(ctx, base, kMaxBuckets * 4u);
    if (!g_guest.world_mtx_va || !g_guest.shader_ctn_va || !g_guest.shader_ptrs_va) {
        g_guest.failed = true;
        return false;
    }

    for (uint32_t i = 0; i < kMaxBuckets; ++i) {
        const uint32_t s_va = GuestAlloc(ctx, base, 0x10u);
        if (!s_va) {
            g_guest.failed = true;
            return false;
        }
        std::memset(kernel::HostPtr(s_va), 0, 0x10u);
        ctx.ecx = s_va;
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, kFakeRetAddr);
        sub_000E8900(ctx, base);  // modShader ctor (__thiscall, ret)

        // Assign distinct bucket i ([shader+0x04] bits 7..11) and valid "none" gfxTexture*.
        uint32_t flags = kernel::R32(s_va + 0x04u);
        flags = (flags & ~(0x1Fu << 7)) | ((i & 0x1Fu) << 7);
        kernel::W32(s_va + 0x04u, flags);
        kernel::W32(s_va + 0x08u, none_tex);

        g_guest.shader_va[i] = s_va;
        kernel::W32(g_guest.shader_ptrs_va + i * 4u, s_va);
    }

    kernel::W32(g_guest.shader_ctn_va + 0x00u, 0u);
    kernel::W32(g_guest.shader_ctn_va + 0x04u, g_guest.shader_ptrs_va);
    g_guest.last_none_tex = none_tex;
    g_guest.initialized = true;
    LOGI("[OK] mod_world: initialized native modShader table (%u buckets, noneTex=0x%X)",
         kMaxBuckets, none_tex);
    return true;
}

uint32_t BuildGuestModelFromMeshFile(X86Context& ctx, uint8_t* base,
                                     const std::string& virtual_rel,
                                     const std::string& host_mesh_path,
                                     const std::string& mod_dir) {
    // Make sure virtual asset mapping is active for files.cpp Resolve("D:\__mc3dr_mesh\...").
    game::mods::RegisterRuntimeOverride(virtual_rel, host_mesh_path);

    std::string win_rel = virtual_rel;
    for (char& ch : win_rel) {
        if (ch == '/') ch = '\\';
    }
    const std::string xbox_path = "D:\\" + win_rel;

    const uint32_t stream_va = GuestOpenStream(ctx, base, xbox_path);
    if (!stream_va) {
        WriteModLog(mod_dir, logx::Level::Error, "native mesh stream open failed: " + host_mesh_path);
        return 0u;
    }

    const uint32_t hdr_va = GuestAlloc(ctx, base, 32u);
    const uint32_t tok_va = GuestAlloc(ctx, base, 0x100u);
    const uint32_t msh_va = GuestAlloc(ctx, base, 0x54u);
    const uint32_t mdl_va = GuestAlloc(ctx, base, 0x20u);
    if (!hdr_va || !tok_va || !msh_va || !mdl_va) {
        WriteModLog(mod_dir, logx::Level::Error, "native mesh allocation failed: " + host_mesh_path);
        GuestFree(ctx, base, hdr_va);
        GuestFree(ctx, base, tok_va);
        GuestFree(ctx, base, msh_va);
        GuestFree(ctx, base, mdl_va);
        GuestCloseStream(ctx, base, stream_va);
        return 0u;
    }

    // Consume "version: X.YZ\n" line identically to sub_0032D770 so tokenizer sits at "verts:".
    std::string hdr_line;
    for (int i = 0; i < 64; ++i) {
        if (GuestReadStream(ctx, base, stream_va, hdr_va, 1u) != 1u) break;
        const char ch = static_cast<char>(safe_mem::Read8(hdr_va, 0u));
        if (ch == '\n') break;
        if (ch != '\r') hdr_line.push_back(ch);
    }

    uint32_t is_bin = 0u;
    uint32_t ver = 10u;
    uint32_t tok_vtbl = kDatAsciiTokVtbl;
    if (hdr_line.rfind("version: 2.", 0) == 0 && hdr_line.size() >= 13) {
        is_bin = 1u;
        tok_vtbl = kDatBinTokVtbl;
        const char minor = hdr_line[11];
        ver = (minor >= '0') ? static_cast<uint32_t>(10 + (minor - '0')) : 10u;
    }

    std::memset(kernel::HostPtr(tok_va), 0, 0x100u);
    kernel::W32(tok_va, tok_vtbl);
    ctx.ecx = tok_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, stream_va);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_0020EE80(ctx, base);  // datBaseTokenizer::Init(fiStream*)

    std::memset(kernel::HostPtr(msh_va), 0, 0x54u);
    ctx.ecx = msh_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, 0u);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_000DEB40(ctx, base);  // mshFile::mshFile(0)

    ctx.ecx = msh_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, ver);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, is_bin);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, tok_va);
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_0032C0B0(ctx, base);  // mshFile::Load(tok*, is_bin, ver)
    const bool msh_ok = (ctx.eax & 0xFFu) != 0u;

    GuestCloseStream(ctx, base, stream_va);

    bool mdl_ok = false;
    if (msh_ok) {
        std::memset(kernel::HostPtr(mdl_va), 0, 0x20u);
        kernel::W32(mdl_va, kModModelVtbl);
        ctx.ecx = mdl_va;
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, 0u);
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, 0u);
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, msh_va);
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, kFakeRetAddr);
        sub_000DE6C0(ctx, base);  // modModel::CreateFromMsh(msh*, 0, nullptr)
        mdl_ok = (ctx.eax & 0xFFu) != 0u;
    }

    // Free mshFile buffers and scratch allocations.
    ctx.ecx = msh_va;
    ctx.esp -= 4u;
    kernel::W32(ctx.esp, kFakeRetAddr);
    sub_000DEBC0(ctx, base);

    GuestFree(ctx, base, hdr_va);
    GuestFree(ctx, base, tok_va);
    GuestFree(ctx, base, msh_va);

    if (!mdl_ok) {
        WriteModLog(mod_dir, logx::Level::Error,
                    (msh_ok ? "native model creation failed: " : "native mesh parsing failed: ") + host_mesh_path);
        GuestFree(ctx, base, mdl_va);
        return 0u;
    }

    WriteModLog(mod_dir, logx::Level::Info, "built native model: " + host_mesh_path);
    return mdl_va;
}

void UpdateVisibleCountLocked() {
    uint32_t vis = 0;
    for (const auto& inst : g_instances) {
        if (inst.visible) ++vis;
    }
    g_visible_count.store(vis, std::memory_order_relaxed);
}

uint32_t FloatBits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

uint32_t EnsureFxScratch(X86Context& ctx, uint8_t* base) {
    if (!g_guest.fx_scratch_va) {
        g_guest.fx_scratch_va = GuestAlloc(ctx, base, 768u);
        if (g_guest.fx_scratch_va) {
            std::memset(kernel::HostPtr(g_guest.fx_scratch_va), 0, 768u);
        }
    }
    return g_guest.fx_scratch_va;
}

struct ScopedGuestCallRegs {
    X86Context& ctx;
    uint32_t eax, ebx, ecx, edx, esi, edi, ebp, esp;
    explicit ScopedGuestCallRegs(X86Context& c)
        : ctx(c),
          eax(c.eax), ebx(c.ebx), ecx(c.ecx), edx(c.edx),
          esi(c.esi), edi(c.edi), ebp(c.ebp), esp(c.esp) {}
    ~ScopedGuestCallRegs() {
        ctx.eax = eax; ctx.ebx = ebx; ctx.ecx = ecx; ctx.edx = edx;
        ctx.esi = esi; ctx.edi = edi; ctx.ebp = ebp; ctx.esp = esp;
    }
};

}  // namespace

bool LoadMesh(const std::string& path, uint32_t& out_mesh_id, const std::string& mod_dir) {
    if (path.empty()) return false;
    const std::filesystem::path src(path);
    const std::string ext = ToLowerAscii(src.extension().string());
    std::filesystem::path host_mesh = src;
    std::error_code ec;
    if (ext == ".obj") {
        auto sibling = src;
        sibling.replace_extension(".mesh");
        if (std::filesystem::is_regular_file(sibling, ec)) host_mesh = sibling;
    }
    if (!std::filesystem::is_regular_file(host_mesh, ec)) {
        WriteModLog(mod_dir, logx::Level::Warn, "mesh file not found: " + path);
        return false;
    }

    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (auto it = g_path_to_id.find(path); it != g_path_to_id.end()) {
            out_mesh_id = it->second;
            return true;
        }
    }

    if (ext == ".obj") {
        if (host_mesh == src) {
            const uint64_t key = Fnv1a64(path);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%016llx.mesh", static_cast<unsigned long long>(key));
            host_mesh = src.parent_path() / ".mc3_cache" / buf;
            if (!ConvertObjToMc3Mesh(src, host_mesh)) {
                WriteModLog(mod_dir, logx::Level::Warn, "OBJ conversion failed: " + path);
                return false;
            }
            WriteModLog(mod_dir, logx::Level::Info, "converted OBJ: " + host_mesh.string());
        }
    } else if (ext != ".mesh") {
        WriteModLog(mod_dir, logx::Level::Warn, "expected .mesh or .obj: " + path);
        return false;
    }

    std::vector<MaterialDef> mats;
    float radius = 1.0f;
    MeshGroundPoint ground_point{};
    bool has_ground_point = false;
    if (!ParseMeshMetadata(host_mesh, mats, radius, ground_point, has_ground_point)) {
        WriteModLog(mod_dir, logx::Level::Warn, "invalid MC3 mesh header: " + host_mesh.string());
        return false;
    }

    std::lock_guard<std::mutex> lk(g_mu);
    if (auto it = g_path_to_id.find(path); it != g_path_to_id.end()) {
        out_mesh_id = it->second;
        return true;
    }

    const uint32_t id = g_next_mesh_id++;
    MeshEntry entry;
    entry.id = id;
    entry.mod_dir = mod_dir;
    entry.host_mesh_path = host_mesh.string();
    entry.virtual_rel_path = "__mc3dr_mesh/m_" + std::to_string(id) + ".mesh";
    entry.materials = std::move(mats);
    entry.ground_point = ground_point;
    entry.has_ground_point = has_ground_point;
    entry.radius = radius;

    // Register at stream open only. Lua init already holds the SDK scan lock.
    g_meshes.emplace(id, std::move(entry));
    g_path_to_id[path] = id;
    out_mesh_id = id;
    WriteModLog(mod_dir, logx::Level::Info, "registered mesh #" + std::to_string(id) + ": " + host_mesh.filename().string());
    return true;
}

bool LoadObj(const std::string& obj_path, uint32_t& out_mesh_id) {
    return LoadMesh(obj_path, out_mesh_id);
}

static bool Spawn(uint32_t mesh_id, float x, float y, float z, Scale3 scale,
                  float spin_deg_per_sec, float bob_amp, int32_t city_id, uint32_t& out_inst_id) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_meshes.find(mesh_id) == g_meshes.end()) return false;

    MeshInstance inst;
    inst.id = g_next_inst_id++;
    inst.mesh_id = mesh_id;
    inst.x = x;
    inst.y = y;
    inst.z = z;
    inst.scale = scale;
    inst.spin_speed = spin_deg_per_sec;
    inst.bob_amp = std::max(0.0f, bob_amp);
    inst.city_id = city_id;
    inst.visible = true;
    g_instances.push_back(inst);
    UpdateVisibleCountLocked();
    out_inst_id = inst.id;
    return true;
}

bool SpawnMesh(uint32_t mesh_id, float x, float y, float z,
               float scale, float spin_deg_per_sec, float bob_amp,
               int32_t city_id, uint32_t& out_inst_id) {
    const float s = scale > 0.01f ? scale : 1.0f;
    return Spawn(mesh_id, x, y, z, {s, s, s}, spin_deg_per_sec, bob_amp, city_id, out_inst_id);
}

bool SpawnMeshScaled(uint32_t mesh_id, float x, float y, float z,
                     float scale_x, float scale_y, float scale_z,
                     float spin_deg_per_sec, float bob_amp,
                     int32_t city_id, uint32_t& out_inst_id) {
    Scale3 scale{scale_x, scale_y, scale_z};
    return scale.Validate() && Spawn(mesh_id, x, y, z, scale, spin_deg_per_sec, bob_amp, city_id, out_inst_id);
}

bool SetMeshScale(uint32_t inst_id, float scale_x, float scale_y, float scale_z) {
    Scale3 scale{scale_x, scale_y, scale_z};
    if (!scale.Validate()) return false;
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& inst : g_instances) {
        if (inst.id == inst_id) {
            inst.scale = scale;
            return true;
        }
    }
    return false;
}

bool SetMeshPos(uint32_t inst_id, float x, float y, float z) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& inst : g_instances) {
        if (inst.id == inst_id) {
            inst.x = x;
            inst.y = y;
            inst.z = z;
            return true;
        }
    }
    return false;
}

bool SetMeshVisible(uint32_t inst_id, bool visible) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto& inst : g_instances) {
        if (inst.id == inst_id) {
            inst.visible = visible;
            UpdateVisibleCountLocked();
            return true;
        }
    }
    return false;
}

bool RemoveMesh(uint32_t inst_id) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (size_t i = 0; i < g_instances.size(); ++i) {
        if (g_instances[i].id == inst_id) {
            g_instances.erase(g_instances.begin() + static_cast<ptrdiff_t>(i));
            UpdateVisibleCountLocked();
            return true;
        }
    }
    return false;
}

void ClearAll(bool preserve_cars) {
    std::lock_guard<std::mutex> lk(g_mu);
    std::erase_if(g_meshes, [preserve_cars](const auto& pair) {
        if (preserve_cars && cars::UsesMesh(pair.first)) return false;
        if (pair.second.guest_model_va) g_pending_free_models.push_back(pair.second.guest_model_va);
        return true;
    });
    g_instances.clear();
    std::erase_if(g_path_to_id, [](const auto& pair) { return !g_meshes.contains(pair.second); });
    g_visible_count.store(0, std::memory_order_relaxed);
}

bool HasVisibleInstances() {
    return g_visible_count.load(std::memory_order_relaxed) > 0u;
}

bool SpawnCollectibleParticles(X86Context& ctx, uint8_t* base,
                               float x, float y, float z, float ground_y) {
    if (!base || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    if (!std::isfinite(ground_y)) ground_y = y - 1.15f;
    if (safe_mem::Read8(0x004D8324u, 1u) != 0u) return false;

    const ScopedGuestCallRegs saved(ctx);
    const uint32_t call_esp = (saved.esp - 128u) & ~0xFu;
    if (call_esp < 0x10000u || !safe_mem::CanAccess(call_esp - 0x400u, 0x480u)) {
        return false;
    }

    const uint32_t scratch = EnsureFxScratch(ctx, base);
    if (!scratch) return false;

    // Layout inside scratch[0..255] mirroring sub_001A1640 collectible burst parameters:
    const uint32_t pos_va    = scratch + 0x00u;  // float[3]
    const uint32_t bvel_va   = scratch + 0x10u;  // float[3] = {0, 5.0, 0}
    const uint32_t spread_va = scratch + 0x20u;  // float[3] = {15.0, 2.0, 15.0}
    const uint32_t col1_va   = scratch + 0x30u;  // float[4] = {0.8, 0.8, 1.0, 1.0}
    const uint32_t col2_va   = scratch + 0x40u;  // float[4] = {0.8, 0.5, 0.5, 0.0}

    const float pos_v[3]    = {x, y, z};
    const float bvel_v[3]   = {0.0f, 5.0f, 0.0f};
    const float spread_v[3] = {15.0f, 2.0f, 15.0f};
    const float col1_v[4]   = {0.8f, 0.8f, 1.0f, 1.0f};
    const float col2_v[4]   = {0.8f, 0.5f, 0.5f, 0.0f};
    std::memcpy(kernel::HostPtr(pos_va), pos_v, sizeof(pos_v));
    std::memcpy(kernel::HostPtr(bvel_va), bvel_v, sizeof(bvel_v));
    std::memcpy(kernel::HostPtr(spread_va), spread_v, sizeof(spread_v));
    std::memcpy(kernel::HostPtr(col1_va), col1_v, sizeof(col1_v));
    std::memcpy(kernel::HostPtr(col2_va), col2_v, sizeof(col2_v));

    ctx.esp = call_esp;
    ctx.esp -= 4u; kernel::W32(ctx.esp, FloatBits(0.25f));     // drag / scale
    ctx.esp -= 4u; kernel::W32(ctx.esp, FloatBits(ground_y));  // floor bounce Y
    ctx.esp -= 4u; kernel::W32(ctx.esp, FloatBits(2.0f));      // lifetime (sec)
    ctx.esp -= 4u; kernel::W32(ctx.esp, col2_va);              // end color RGBA
    ctx.esp -= 4u; kernel::W32(ctx.esp, col1_va);              // start color RGBA
    ctx.esp -= 4u; kernel::W32(ctx.esp, spread_va);            // velocity spread
    ctx.esp -= 4u; kernel::W32(ctx.esp, bvel_va);              // base velocity
    ctx.esp -= 4u; kernel::W32(ctx.esp, pos_va);               // world XYZ
    ctx.esp -= 4u; kernel::W32(ctx.esp, 0x1F4u);               // 500 particles
    ctx.esp -= 4u; kernel::W32(ctx.esp, kFakeRetAddr);
    sub_00036F60(ctx, base);
    ctx.esp += 0x24u;  // cdecl 9 args
    return true;
}

bool LoadCarObj(cars::VehicleDef& def, const std::string& dir, std::string& error,
                std::vector<uint32_t>& loaded_parts) {
    auto fail = [&](const std::string& why) { error = why; return false; };
    namespace fs = std::filesystem;
    std::error_code ec;
    auto local_file = [&](const std::string& relative) -> fs::path {
        auto file = fs::path(dir);
        for (const auto& component : fs::path(relative)) {
            if (component.is_absolute() || component == "..") return {};
            file /= component;
            if (fs::is_symlink(file, ec) || ec) return {};
        }
        return fs::is_regular_file(file, ec) ? file : fs::path{};
    };
    const auto path = local_file(def.obj);
    if (ToLowerAscii(path.extension().string()) != ".obj" || fs::file_size(path, ec) > (512u << 20) || ec ||
        !(def.units > 0 && def.units <= 10000) || def.wheels.size() > 8) return fail("invalid OBJ path, size or units");
    std::ifstream in(path);
    if (!in) return fail("cannot open " + def.obj);
    int axes[3], signs[3], mask = 0;
    std::istringstream mapping(def.axes);
    std::string word;
    for (int i = 0; i < 3; ++i) {
        if (!(mapping >> word)) return fail("expected three axes");
        signs[i] = word.starts_with('-') ? -1 : 1;
        if (signs[i] < 0) word.erase(0, 1);
        if (word.size() != 1 || word[0] < 'x' || word[0] > 'z') return fail("invalid axis");
        axes[i] = word[0] - 'x';
        mask |= 1 << axes[i];
    }
    if (mask != 7 || mapping >> word) return fail("expected x, y and z once each");
    std::unordered_map<std::string, size_t> groups;
    struct Builder {
        Geometry batches;
        std::unordered_map<uint64_t, uint16_t> lookup;
    };
    std::vector<Builder> builders(1);
    std::vector<Vec3> origins(1);
    std::vector<bool> part_seen(1, false);
    std::vector<size_t> wheel_parts;
    std::vector<size_t> detail_parts;
    size_t rider_part = 0;
    auto add_part = [&](const std::string& group_names, Vec3 origin, size_t& part) {
        if (group_names.empty()) {
            error = "OBJ attachment requires groups";
            return false;
        }
        part = builders.size();
        builders.emplace_back();
        origins.push_back(origin);
        part_seen.push_back(false);
        std::istringstream names(group_names);
        size_t count = 0;
        while (names >> word) {
            if (!groups.emplace(word, part).second) {
                error = "duplicate OBJ attachment group: " + word;
                return false;
            }
            ++count;
        }
        if (!count) {
            error = "OBJ attachment requires groups";
            return false;
        }
        return true;
    };
    for (const auto& wheel : def.wheels) {
        size_t part = 0;
        if (!add_part(wheel.groups, {wheel.x, wheel.y, wheel.z}, part)) return false;
        wheel_parts.push_back(part);
    }
    if (def.has_rider &&
        !add_part(def.rider.groups, {def.rider.x, def.rider.y, def.rider.z}, rider_part)) return false;
    for (const auto& detail : def.details) {
        size_t part = 0;
        if (!add_part(detail.part.groups, {detail.part.x, detail.part.y, detail.part.z}, part)) return false;
        detail_parts.push_back(part);
    }
    const size_t first_option = builders.size();
    std::vector<Vec2> uvs;
    std::unordered_map<std::string, std::shared_ptr<media::Texture>> images;
    std::unordered_set<std::string> textured_materials, missing_groups;
    auto load_texture = [&](auto& layer) {
        if (layer.material_name.empty()) return fail("texture requires material_name");
        textured_materials.insert(layer.material_name);
        auto& image = images[layer.texture];
        if (!image) {
            image = media::LoadCarTexture(local_file(layer.texture));
            if (!image) return fail("invalid BGRA texture or vehicle texture budget exceeded: " + layer.texture);
        }
        layer.image = image;
        return true;
    };
    for (auto& layer : def.base_textures) if (!load_texture(layer)) return false;
    for (auto& option : def.appearance_options) {
        size_t part;
        if (!option.groups.empty()) {
            std::istringstream names(option.groups);
            std::string name;
            if (option.category == "wheels") {
                for (const auto& wheel : def.wheels) {
                    if (!(names >> name)) return fail("expected one group per replacement wheel");
                    if (!add_part(name, {wheel.x, wheel.y, wheel.z}, part)) return false;
                }
                if (def.wheels.empty() || names >> name) return fail("wheel count mismatch");
                option.meshes.resize(def.wheels.size());
            } else {
                if (!add_part(option.groups, {}, part)) return false;
                while (names >> name) missing_groups.insert(name);
                option.meshes.resize(1);
            }
        }
        if (!option.texture.empty() && !load_texture(option)) return false;
    }
    std::vector<Vec3> positions, normals;
    std::vector<std::string> materials;
    std::unordered_map<std::string, MaterialDef> library;
    std::string line, material, group, object;
    struct Corner { int v, n, uv; };
    std::vector<Corner> face;
    size_t faces = 0, triangles = 0, total_vertices = 0;
    while (std::getline(in, line)) {
        if (line.size() > 1048576) return fail("OBJ line too long");
        if (auto comment = line.find('#'); comment != std::string::npos) line.resize(comment);
        const auto start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos) continue;
        const auto delim = line.find_first_of(" \t\r", start);
        if (delim == std::string::npos) continue;
        const std::string_view cmd(line.data()+start, delim-start);
        const char* p = line.c_str()+delim;
        if (cmd == "v" || cmd == "vn") {
            float a[3];
            for (float& v : a) {
                char* end;
                v = std::strtof(p, &end);
                if (p == end || !std::isfinite(v) || std::abs(v) > 1e9f) return fail("invalid OBJ vector");
                p = end;
            }
            auto& pool = cmd == "v" ? positions : normals;
            if (pool.size() >= 5000000) return fail("OBJ vector limit");
            const float scale = cmd == "v" ? def.units : 1;
            pool.push_back({a[axes[0]]*signs[0]*scale, a[axes[1]]*signs[1]*scale, a[axes[2]]*signs[2]*scale});
        } else if (cmd == "vt" && !images.empty()) {
            Vec2 uv;
            std::istringstream values(p);
            if (!(values >> uv.u >> uv.v) || !(std::abs(uv.u) <= 1024 && std::abs(uv.v) <= 1024) || uvs.size() >= 5000000)
                return fail("invalid OBJ texture coordinate");
            uvs.push_back({uv.u, 1 - uv.v});
        } else if (cmd == "mtllib") {
            const auto file = Trim(p);
            if (file.empty() || file.find_first_of("/\\:") != std::string::npos || file == "..") return fail("MTL must be beside OBJ");
            const auto mtl = path.parent_path()/file;
            if (fs::is_symlink(mtl, ec) || fs::file_size(mtl, ec) > (4u<<20) || ec)
                return fail("missing or oversized MTL: " + file);
            library.merge(ParseMtlFile(mtl));
        } else if (cmd == "usemtl") material = Trim(p);
        else if (cmd == "g") group = Trim(p);
        else if (cmd == "o") { object = Trim(p); group.clear(); }
        else if (cmd == "f") {
            const auto end = line.c_str()+line.size();
            face.clear();
            auto index = [&](size_t size) {
                int raw = 0;
                auto result = std::from_chars(p, end, raw);
                if (result.ec != std::errc{}) return -1;
                p = result.ptr;
                int i = ResolveObjIdx(raw, size);
                return i >= 0 && size_t(i) < size ? i : -1;
            };
            while (p < end) {
                while (p < end && *p <= ' ') ++p;
                if (p == end) break;
                int v = index(positions.size()), n = -1, uv = -1;
                if (v < 0 || face.size() >= 65535) return fail("invalid OBJ face");
                if (*p == '/') {
                    ++p;
                    if (!images.empty() && p < end && *p > ' ' && *p != '/') {
                        uv = index(uvs.size());
                        if (uv < 0) return fail("invalid texture coordinate index");
                    } else while (p < end && *p > ' ' && *p != '/') ++p;
                    if (*p == '/') {
                        ++p;
                        n = index(normals.size());
                        if (n < 0) return fail("invalid normal index");
                    }
                }
                if (*p > ' ') return fail("malformed OBJ index");
                face.push_back({v,n,uv});
            }
            if (face.size() < 3 || (triangles += face.size()-2) > 5000000) return fail("invalid face or triangle limit");
            ++faces;
            auto it = groups.end();
            std::istringstream group_names(group);
            while (group_names >> word) {
                auto match = groups.find(word);
                if (match == groups.end()) continue;
                if (it != groups.end() && it->second != match->second)
                    return fail("OBJ face matches groups from different vehicle attachments");
                it = match;
                part_seen[match->second] = true;
                if (match->second >= first_option) missing_groups.erase(word);
            }
            if (it == groups.end()) {
                it = groups.find(object);
                if (it != groups.end()) {
                    part_seen[it->second] = true;
                    if (it->second >= first_option) missing_groups.erase(object);
                }
            }
            const size_t part = it == groups.end() ? 0 : it->second;
            auto& builder = builders[part];
            auto& batches = builder.batches;
            auto mat = std::find(materials.begin(), materials.end(), material);
            int id = static_cast<int>(mat - materials.begin());
            if (mat == materials.end()) {
                if (materials.size() >= 256) return fail("OBJ material limit");
                materials.push_back(material);
            }
            const bool textured = textured_materials.contains(material);
            for (size_t i = 2; i < face.size(); ++i) {
                if (batches.empty() || batches.back().material != id || batches.back().vertices.size() > 60000 ||
                    batches.back().indices.size() >= 180000) {
                    if (batches.size() >= 8192) return fail("OBJ batch limit");
                    batches.push_back(Batch{id, {}, {}, {}});
                    builder.lookup.clear();
                }
                auto& batch = batches.back();
                Vec3 normal{};
                if (face[0].n < 0 || face[i-1].n < 0 || face[i].n < 0)
                    normal = FaceNormal(positions[face[0].v],positions[face[i-1].v],positions[face[i].v]);
                for (auto c : {face[0], face[i-1], face[i]}) {
                    uint64_t key = (uint64_t(c.v) << 32) | uint32_t(c.n);
                    auto idx = static_cast<uint16_t>(batch.vertices.size());
                    if (c.n >= 0 && !textured) idx = builder.lookup.emplace(key,idx).first->second;
                    if (idx == batch.vertices.size()) {
                        if (++total_vertices > 7000000) return fail("OBJ vertex budget exceeded");
                        Vec3 pos = positions[c.v], origin = origins[part];
                        batch.vertices.push_back({{pos.x-origin.x,pos.y-origin.y,pos.z-origin.z},c.n < 0 ? normal : normals[c.n]});
                        if (textured) {
                            if (c.uv < 0) return fail("textured material requires UVs: " + material);
                            batch.textured.push_back({batch.vertices.back(), uvs[c.uv].u, uvs[c.uv].v});
                        }
                    }
                    batch.indices.push_back(idx);
                }
            }
        }
    }
    if (!in.eof() || !faces) return fail("incomplete OBJ");
    if (!missing_groups.empty()) return fail("missing OBJ option group: " + *missing_groups.begin());
    for (size_t i = 1; i < part_seen.size(); ++i) {
        if (!part_seen[i]) return fail("OBJ attachment group not found");
    }
    auto resolve = [&](const std::string& name, int& id) {
        if (name.empty()) return true;
        auto it = std::find(materials.begin(), materials.end(), name);
        if (it == materials.end()) return fail("unknown appearance material: " + name);
        id = int(it - materials.begin());
        return true;
    };
    if (!resolve(def.paint_name, def.paint_material) || !resolve(def.secondary_name, def.secondary_material) ||
        !resolve(def.tertiary_name, def.tertiary_material)) return false;
    for (auto& layer : def.base_textures) if (!resolve(layer.material_name, layer.material)) return false;
    for (auto& option : def.appearance_options) if (!resolve(option.material_name, option.material)) return false;
    std::vector<MaterialDef> mats;
    for (const auto& name : materials) mats.push_back(library.contains(name) ? library.at(name) : MaterialDef{});
    for (const auto& b : builders) if (b.batches.empty()) return fail("empty car part");
    std::lock_guard lock(g_mu);
    loaded_parts.reserve(builders.size());
    for (size_t i = 0; i < builders.size(); ++i) {
        MeshEntry entry;
        entry.id = g_next_mesh_id++;
        entry.mod_dir = dir;
        entry.host_mesh_path = path.string();
        entry.materials = mats;
        for (const auto& batch : builders[i].batches) {
            for (const auto& vertex : batch.vertices) {
                const auto& p = vertex.position;
                if (!entry.has_ground_point || p.y < entry.ground_point.y) {
                    entry.ground_point = {p.x, p.y, p.z};
                    entry.has_ground_point = true;
                }
            }
        }
        entry.geometry = std::make_shared<Geometry>(std::move(builders[i].batches));
        loaded_parts.push_back(entry.id);
        g_meshes.emplace(entry.id, std::move(entry));
    }
    def.body_mesh = loaded_parts[0];
    for (size_t i = 0; i < wheel_parts.size(); ++i) def.wheels[i].mesh = loaded_parts[wheel_parts[i]];
    if (def.has_rider) def.rider.mesh = loaded_parts[rider_part];
    for (size_t i = 0; i < detail_parts.size(); ++i) def.details[i].part.mesh = loaded_parts[detail_parts[i]];
    size_t next = first_option;
    for (auto& option : def.appearance_options) for (auto& mesh : option.meshes) mesh = loaded_parts[next++];
    WriteModLog(dir, logx::Level::Info, def.obj + ": " + std::to_string(faces) + " faces, " + std::to_string(triangles) + " triangles");
    return true;
}

void DiscardCarObj(const std::vector<uint32_t>& loaded_parts) {
    std::lock_guard lock(g_mu);
    for (auto id : loaded_parts) g_meshes.erase(id);
}

namespace {
void ResolveCarPartBloom(const float* color, bool is_emissive_detail, float detail_emission,
                         const cars::BloomConfig& cfg, float& out_emission, float& out_alpha,
                         bool& out_write_alpha) {
    if (!cfg.active) {
        out_emission = is_emissive_detail ? detail_emission : 0.15f;
        out_alpha = 1.0f;
        out_write_alpha = false;
        return;
    }
    if (cfg.power <= 0.0f) {
        out_emission = 0.0f;
        out_alpha = 1.0f;
        out_write_alpha = false;
        return;
    }
    const float raw_emission = is_emissive_detail ? detail_emission : 0.15f;
    const float strength = cfg.power * cfg.intensity;
    out_emission = std::clamp(raw_emission * strength, 0.0f, 4.0f);
    const float luma = 0.299f * color[0] + 0.587f * color[1] + 0.114f * color[2] + raw_emission;
    const float excess = std::max(0.0f, luma - cfg.threshold);
    const float bloom_alpha = std::clamp(excess * strength, 0.0f, 1.0f);
    out_write_alpha = (bloom_alpha > 0.001f);
    out_alpha = out_write_alpha ? bloom_alpha : 1.0f;
}

const float* MaterialColor(const CarPart& part, int material, const float* fallback) {
    if (part.has_color) return part.color.data();
    const auto found = std::find_if(part.material_overrides.rbegin(), part.material_overrides.rend(),
                                    [material](const CarPart::MaterialOverride& override) {
                                        return override.material == material;
                                    });
    if (found != part.material_overrides.rend()) return found->color.data();
    return part.paint_material == material ? part.paint.data() : fallback;
}

bool BindCarTextures(gpu::State& state, const CarPart& part, const Batch& batch) {
    const CarPart::TextureOverride* layers[2] = {};
    for (const auto& texture : part.textures) {
        if (texture.material == batch.material) layers[texture.vinyl] = &texture;
    }
    size_t slot = 0;
    for (const auto* layer : layers) {
        if (!layer || batch.textured.empty()) continue;
        const auto handle = media::UploadTexture(layer->image);
        if (!handle) continue;
        state.textures[slot] = handle;
        auto& stage = state.tss[slot];
        stage = {};
        // Both stages use UV0. Blend vinyl alpha over the lit paint or livery.
        stage[gpu::kTssColorOp] = layer->vinyl ? 14 : 4;
        stage[gpu::kTssColorArg1] = 2;
        stage[gpu::kTssColorArg2] = slot ? 1 : 0;
        stage[gpu::kTssAlphaOp] = 1;
        stage[gpu::kTssResultArg] = 1;
        stage[gpu::kTssMinFilter] = stage[gpu::kTssMagFilter] = 2;
        stage[gpu::kTssAddressU] = stage[gpu::kTssAddressV] = stage[gpu::kTssAddressW] = 1;
        ++slot;
    }
    for (size_t i = slot; i < 2; ++i) {
        state.textures[i] = 0;
        state.tss[i][gpu::kTssColorOp] = 1;
    }
    return slot != 0;
}
}  // namespace

bool DrawObjParts(const std::vector<CarPart>& parts, bool shared_materials) {
    struct Draw { std::shared_ptr<const Geometry> geometry; std::vector<MaterialDef> mats; };
    std::vector<Draw> draws;
    {
        std::lock_guard lock(g_mu);
        for (const auto& part : parts) {
            auto it = g_meshes.find(part.mesh_id);
            if (it == g_meshes.end() || !it->second.geometry) return false;
            draws.push_back({it->second.geometry, it->second.materials});
        }
    }
    // A private state copy avoids changing the guest's shader and material caches.
    auto state = std::make_unique<gpu::State>(d3d::State());
    auto& s = *state;
    s.vs.reset(); s.ps.reset(); s.vs_handle = 0x12; // XYZ, normal
    s.streams = {}; s.textures = {}; s.palettes = {};
    s.index_buffer = s.index_data = s.base_vertex = 0;
    for (auto& stage : s.tss) stage[gpu::kTssColorOp] = stage[gpu::kTssAlphaOp] = 1;
    for (auto key : {gpu::kRsVertexBlend,gpu::kRsStencilEnable,gpu::kRsFogEnable,gpu::kRsColorVertex,
                     gpu::kRsDiffuseMaterialSource,gpu::kRsAmbientMaterialSource,gpu::kRsSpecularMaterialSource,
                     gpu::kRsEmissiveMaterialSource,gpu::kRsPsTextureModes,gpu::kRsZBias}) s.rs[key] = 0;
    s.rs[gpu::kRsLighting] = s.rs[gpu::kRsNormalizeNormals] = s.rs[gpu::kRsZEnable] = s.rs[gpu::kRsCullMode] = 1;
    s.rs[gpu::kRsSpecularEnable] = s.rs[gpu::kRsLocalViewer] = 1;
    s.rs[gpu::kRsFillMode] = s.rs[gpu::kRsBackFillMode] = 3;
    s.rs[gpu::kRsAmbient] = 0xff808080;
    s.simple[gpu::kMBlendEnable>>2] = s.simple[gpu::kMAlphaTestEnable>>2] = 0;
    s.simple[gpu::kMZWriteEnable>>2] = 1;
    s.simple[gpu::kMZFunc>>2] = 0x203;
    // Match MC3's native vehModel::Render (0x07 -> 0x00010101, RGB only):
    // writing BackBuffer alpha=1.0 triggers mcFbGlow (m_useFbAlpha=1) across
    // the entire vehicle body and overblooms white paint.
    s.simple[gpu::kMColorWriteEnable>>2] = 0x00010101;
    s.light_enable = 1;
    auto& light = s.lights[0]; light = {}; light[0] = 3;
    for (int j = 1; j <= 4; ++j) light[j] = FloatBits(1.00f);   // Diffuse
    for (int j = 5; j <= 8; ++j) light[j] = FloatBits(1.00f);   // Specular
    for (int j = 9; j <= 11; ++j) light[j] = FloatBits(0.55f);  // Ambient
    light[12] = FloatBits(1.0f);
    light[16] = FloatBits(-0.42f); light[17] = FloatBits(-0.76f); light[18] = FloatBits(0.49f);
    for (size_t i = 0; i < draws.size(); ++i) {
        const auto& part = parts[i];
        const auto& style = shared_materials ? parts.front() : part;
        const bool is_emissive_detail = (part.emission >= 0.0f);
        auto& matrix = s.transforms[256];
        matrix = {}; matrix[15] = 1;
        for (int row = 0; row < 4; ++row) std::copy_n(part.matrix.data()+row*3,3,matrix.data()+row*4);
        for (const auto& batch : *draws[i].geometry) {
            const auto& mat = draws[i].mats[batch.material];
            const float* color = MaterialColor(style, batch.material, mat.kd);
            float emission = 0.15f;
            float diff_alpha = 1.0f;
            bool write_alpha = false;
            ResolveCarPartBloom(color, is_emissive_detail, part.emission, part.bloom,
                                emission, diff_alpha, write_alpha);
            s.simple[gpu::kMColorWriteEnable>>2] = write_alpha ? 0x01010101u : 0x00010101u;
            s.material = {color[0],color[1],color[2],diff_alpha, color[0]*.5f,color[1]*.5f,color[2]*.5f,1,
                          mat.ks[0],mat.ks[1],mat.ks[2],1, color[0]*emission,color[1]*emission,color[2]*emission,1,mat.power};
            const bool textured = BindCarTextures(s, style, batch);
            s.vs_handle = textured ? 0x112 : 0x12;
            const void* vertices = textured ? static_cast<const void*>(batch.textured.data()) : batch.vertices.data();
            const size_t stride = textured ? sizeof(TexturedVertex) : sizeof(Vertex);
            if (!d3d::SubmitModTriangles(s, vertices, batch.vertices.size() * stride,
                                         batch.indices.data(), batch.indices.size())) return false;
        }
    }
    return !draws.empty();
}

bool ValidCarMesh(uint32_t id, const std::string& dir, int material) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_meshes.find(id);
    return it != g_meshes.end() && it->second.mod_dir == dir &&
           (it->second.geometry || it->second.materials.size() <= kMaxBuckets) && material >= -1 &&
           material < static_cast<int>(it->second.materials.size());
}

bool GetMeshGroundPoint(uint32_t id, MeshGroundPoint& out) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto it = g_meshes.find(id);
    if (it == g_meshes.end() || !it->second.has_ground_point) return false;
    out = it->second.ground_point;
    return true;
}

static bool RenderMeshes(X86Context& ctx, uint8_t* base, const std::vector<CarPart>* car) {
    // Drain pending guest model destructors on the render thread even if no visible instances exist.
    std::vector<uint32_t> to_free;
    std::vector<MeshInstance> active_insts;
    struct PendingMesh {
        uint32_t id;
        std::string vrel;
        std::string host;
        std::string mod_dir;
    };
    std::vector<PendingMesh> to_build;
    struct ReadyMesh {
        uint32_t model_va;
        std::vector<MaterialDef> mats;
    };
    std::unordered_map<uint32_t, ReadyMesh> ready_meshes;

    {
        std::lock_guard<std::mutex> lk(g_mu);
        to_free.swap(g_pending_free_models);

        if (car) {
            for (const auto& part : *car) {
                MeshInstance inst;
                inst.mesh_id = part.mesh_id;
                active_insts.push_back(inst);
            }
        } else if (!g_instances.empty() &&
                   static_cast<UiContext>(Telemetry().ui_context.load()) == UiContext::Gameplay &&
                   !aspect_fix::ShouldSkipWorldForCityMap()) {
            const auto city = static_cast<int32_t>(safe_mem::Read32(safe_mem::Read32(kCityIdPtrGlobal), ~0u));
            for (const auto& inst : g_instances) {
                if (inst.visible && (inst.city_id < 0 || city < 0 || inst.city_id == city)) active_insts.push_back(inst);
            }
        }
        for (const auto& inst : active_insts) {
            auto it = g_meshes.find(inst.mesh_id);
            if (it == g_meshes.end()) continue;
            auto& mesh = it->second;
            if (!mesh.guest_attempted) {
                mesh.guest_attempted = true;
                to_build.push_back({mesh.id, mesh.virtual_rel_path, mesh.host_mesh_path, mesh.mod_dir});
            } else if (mesh.guest_ok && mesh.guest_model_va) {
                ready_meshes.try_emplace(mesh.id, ReadyMesh{mesh.guest_model_va, mesh.materials});
            }
        }
    }

    if (to_free.empty() && active_insts.empty()) return false;

    Matrix34 saved_pipeline{};
    std::array<float, 16> saved_device{};
    if (car) {
        std::memcpy(saved_pipeline.data(), base + 0x00507BB0u, sizeof(saved_pipeline));
        std::memcpy(saved_device.data(), base + 0x005597D8u, sizeof(saved_device));
    }
    const uint32_t saved_ebx = ctx.ebx;
    const uint32_t saved_esi = ctx.esi;
    const uint32_t saved_edi = ctx.edi;
    const uint32_t saved_ebp = ctx.ebp;

    for (uint32_t mdl_va : to_free) {
        GuestFreeModel(ctx, base, mdl_va);
    }

    if (active_insts.empty()) {
        ctx.ebx = saved_ebx;
        ctx.esi = saved_esi;
        ctx.edi = saved_edi;
        ctx.ebp = saved_ebp;
        return false;
    }

    if (!EnsureGuestRendererCtx(ctx, base)) {
        for (const auto& pm : to_build) {
            if (g_guest.failed) {
                WriteModLog(pm.mod_dir, logx::Level::Error, "could not initialize mesh renderer: " + pm.host);
            } else {
                std::lock_guard<std::mutex> lk(g_mu);
                auto it = g_meshes.find(pm.id);
                if (it != g_meshes.end()) it->second.guest_attempted = false;
            }
        }
        ctx.ebx = saved_ebx;
        ctx.esi = saved_esi;
        ctx.edi = saved_edi;
        ctx.ebp = saved_ebp;
        return false;
    }

    if (!to_build.empty()) {
        for (const auto& pm : to_build) {
            const uint32_t mdl_va = BuildGuestModelFromMeshFile(ctx, base, pm.vrel, pm.host, pm.mod_dir);
            std::lock_guard<std::mutex> lk(g_mu);
            auto mit = g_meshes.find(pm.id);
            if (mit != g_meshes.end()) {
                mit->second.guest_model_va = mdl_va;
                mit->second.guest_ok = (mdl_va != 0u);
                if (mdl_va) {
                    ready_meshes.emplace(pm.id, ReadyMesh{mdl_va, mit->second.materials});
                }
            } else if (mdl_va) {
                GuestFreeModel(ctx, base, mdl_va);
            }
        }
    }

    if (ready_meshes.empty() || (car && std::any_of(car->begin(), car->end(), [&](const CarPart& part) {
            return ready_meshes.find(part.mesh_id) == ready_meshes.end();
        }))) {
        ctx.ebx = saved_ebx;
        ctx.esi = saved_esi;
        ctx.edi = saved_edi;
        ctx.ebp = saved_ebp;
        return false;
    }

    // Snapshot host & guest D3D render states so world/HUD after sub_0021E110 are untouched.
    gpu::State& s = d3d::State();
    const auto saved_ps           = s.ps;
    const auto saved_material     = s.material;
    const auto saved_world        = s.transforms[256];
    const auto saved_light0       = s.lights[0];
    const uint32_t saved_l_en     = s.light_enable;
    const uint32_t saved_lighting = d3d_sync::ReadRenderState(s, gpu::kRsLighting);
    const uint32_t saved_spec     = d3d_sync::ReadRenderState(s, gpu::kRsSpecularEnable);
    const uint32_t saved_norm     = d3d_sync::ReadRenderState(s, gpu::kRsNormalizeNormals);
    const uint32_t saved_cull     = d3d_sync::ReadRenderState(s, gpu::kRsCullMode);
    const uint32_t saved_zen      = d3d_sync::ReadRenderState(s, gpu::kRsZEnable);
    const uint32_t saved_dsrc     = d3d_sync::ReadRenderState(s, gpu::kRsDiffuseMaterialSource);
    const uint32_t saved_asrc     = d3d_sync::ReadRenderState(s, gpu::kRsAmbientMaterialSource);
    const uint32_t saved_ssrc     = d3d_sync::ReadRenderState(s, gpu::kRsSpecularMaterialSource);
    const uint32_t saved_esrc     = d3d_sync::ReadRenderState(s, gpu::kRsEmissiveMaterialSource);
    const uint32_t saved_amb      = d3d_sync::ReadRenderState(s, gpu::kRsAmbient);
    const uint32_t saved_cvtx     = d3d_sync::ReadRenderState(s, gpu::kRsColorVertex);
    const uint32_t saved_sten     = d3d_sync::ReadRenderState(s, gpu::kRsStencilEnable);
    const uint32_t saved_fog      = d3d_sync::ReadRenderState(s, gpu::kRsFogEnable);
    const uint32_t saved_fill     = d3d_sync::ReadRenderState(s, gpu::kRsFillMode);
    const uint32_t saved_blend    = s.simple[gpu::kMBlendEnable >> 2];
    const uint32_t saved_atest    = s.simple[gpu::kMAlphaTestEnable >> 2];
    const uint32_t saved_zwrite   = s.simple[gpu::kMZWriteEnable >> 2];
    const uint32_t saved_zfunc    = s.simple[gpu::kMZFunc >> 2];
    const uint32_t saved_cwrite   = s.simple[gpu::kMColorWriteEnable >> 2];
    const uint32_t saved_tss0_cop = s.tss[0][gpu::kTssColorOp];
    const uint32_t saved_tss0_aop = s.tss[0][gpu::kTssAlphaOp];
    const uint32_t saved_tss1_cop = s.tss[1][gpu::kTssColorOp];
    const uint32_t saved_tss1_aop = s.tss[1][gpu::kTssAlphaOp];
    const uint32_t saved_sh_bits  = safe_mem::Read32(0x00507BA4u, 0u);

    if (saved_ps) d3d_sync::LoadPixelShaderIntoState(s, nullptr);
    d3d_sync::ApplyRenderState(s, gpu::kRsLighting, 1u);
    d3d_sync::ApplyRenderState(s, gpu::kRsSpecularEnable, 1u);
    d3d_sync::ApplyRenderState(s, gpu::kRsNormalizeNormals, 1u);
    d3d_sync::ApplyRenderState(s, gpu::kRsCullMode, 1u);  // D3DCULL_NONE
    d3d_sync::ApplyRenderState(s, gpu::kRsZEnable, 1u);
    d3d_sync::ApplyRenderState(s, gpu::kRsStencilEnable, 0u);
    d3d_sync::ApplyRenderState(s, gpu::kRsFogEnable, 0u);
    d3d_sync::ApplyRenderState(s, gpu::kRsFillMode, 3u);  // D3DFILL_SOLID
    d3d_sync::ApplyRenderState(s, gpu::kRsColorVertex, 0u);
    d3d_sync::ApplyRenderState(s, gpu::kRsDiffuseMaterialSource, 0u);   // D3DMCS_MATERIAL
    d3d_sync::ApplyRenderState(s, gpu::kRsAmbientMaterialSource, 0u);
    d3d_sync::ApplyRenderState(s, gpu::kRsSpecularMaterialSource, 0u);
    d3d_sync::ApplyRenderState(s, gpu::kRsEmissiveMaterialSource, 0u);
    d3d_sync::ApplyRenderState(s, gpu::kRsAmbient, 0xFF808080u);

    // Ensure opaque solid Z-buffered draw with RGBA channels enabled (undo sub_0021E110 alpha/overlay states).
    s.simple[gpu::kMBlendEnable >> 2] = 0u;
    s.simple[gpu::kMAlphaTestEnable >> 2] = 0u;
    s.simple[gpu::kMZWriteEnable >> 2] = 1u;
    s.simple[gpu::kMZFunc >> 2] = 0x203u;  // D3DCMP_LESSEQUAL
    s.simple[gpu::kMColorWriteEnable >> 2] = car ? 0x00010101u : 0x01010101u;
    d3d_sync::ApplyTextureStageState(s, 0u, gpu::kTssColorOp, 1u);  // D3DTOP_DISABLE (use lit material color)
    d3d_sync::ApplyTextureStageState(s, 0u, gpu::kTssAlphaOp, 1u);
    d3d_sync::ApplyTextureStageState(s, 1u, gpu::kTssColorOp, 1u);
    d3d_sync::ApplyTextureStageState(s, 1u, gpu::kTssAlphaOp, 1u);
    if (safe_mem::CanAccess(0x00507BA4u, 4u)) kernel::W32(0x00507BA4u, 0u);
    gpu::MarkStateDirty(gpu::kDirtySimple | gpu::kDirtyRsTss);

    // Install a clean directional key light so untextured collectibles gleam day & night.
    {
        std::array<uint32_t, 26> key{};
        key[0]  = 3u;  // D3DLIGHT_DIRECTIONAL
        key[1]  = FloatBits(1.00f); key[2]  = FloatBits(0.96f); key[3]  = FloatBits(0.90f); key[4]  = FloatBits(1.0f);  // Diffuse
        key[5]  = FloatBits(1.00f); key[6]  = FloatBits(0.96f); key[7]  = FloatBits(0.92f); key[8]  = FloatBits(1.0f);  // Specular
        key[9]  = FloatBits(0.55f); key[10] = FloatBits(0.58f); key[11] = FloatBits(0.64f); key[12] = FloatBits(1.0f);  // Ambient
        key[16] = FloatBits(-0.42f); key[17] = FloatBits(-0.76f); key[18] = FloatBits(0.49f);  // Direction
        key[19] = FloatBits(1000.0f);
        s.lights[0] = key;
        s.light_enable |= 1u;
        gpu::MarkStateDirty(gpu::kDirtyLighting);
    }

    const float time_sec = std::fmod(
        std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count(),
        10000.0f);

    static bool s_logged_first_draw = false;
    for (size_t i = 0; i < active_insts.size(); ++i) {
        const auto& inst = active_insts[i];
        const CarPart* part = car ? &(*car)[i] : nullptr;
        auto rit = ready_meshes.find(inst.mesh_id);
        if (rit == ready_meshes.end()) continue;
        const uint32_t model_va = rit->second.model_va;
        const auto& mats = rit->second.mats;

        if (!s_logged_first_draw) {
            s_logged_first_draw = true;
            LOGI("[OK] mod_world: first draw (%zu active) pos=(%.1f, %.1f, %.1f) scale=(%.2f, %.2f, %.2f)",
                 active_insts.size(), inst.x, inst.y, inst.z, inst.scale.x, inst.scale.y, inst.scale.z);
        }

        const float angle = inst.yaw + inst.spin_speed * time_sec;
        const float bob = (inst.bob_amp > 0.0f)
                              ? (std::sin(time_sec * 2.6f + inst.x * 0.13f + inst.z * 0.17f) * inst.bob_amp)
                              : 0.0f;
        const auto world = part ? part->matrix : inst.scale.World(angle, inst.x, inst.y + bob, inst.z);
        std::memcpy(kernel::HostPtr(g_guest.world_mtx_va), world.data(), sizeof(world));
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, g_guest.world_mtx_va);
        ctx.esp -= 4u;
        kernel::W32(ctx.esp, kFakeRetAddr);
        sub_000E32A0(ctx, base);
        ctx.esp += 4u;  // cdecl

        const float pulse = part ? 1.0f : 0.92f + 0.08f * std::sin(time_sec * 3.5f);
        const uint32_t num_buckets = std::min<uint32_t>(
            static_cast<uint32_t>(std::max<size_t>(1, mats.size())), kMaxBuckets);

        for (uint32_t b = 0; b < num_buckets; ++b) {
            MaterialDef m = (b < mats.size()) ? mats[b] : MaterialDef{};
            const float* override = part ? MaterialColor(*part, static_cast<int>(b), nullptr) : nullptr;
            if (override) {
                for (int c = 0; c < 3; ++c) {
                    m.kd[c] = override[c];
                    m.ka[c] = override[c] * 0.5f;
                }
            }
            const bool is_emissive_detail = (part && part->emission >= 0.0f);
            float emission = 0.35f;
            float diff_alpha = 1.0f;
            if (part) {
                bool write_alpha = false;
                ResolveCarPartBloom(m.kd, is_emissive_detail, part->emission, part->bloom,
                                    emission, diff_alpha, write_alpha);
                s.simple[gpu::kMColorWriteEnable >> 2] = write_alpha ? 0x01010101u : 0x00010101u;
                gpu::MarkStateDirty(gpu::kDirtySimple | gpu::kDirtyLighting);
            } else {
                gpu::MarkStateDirty(gpu::kDirtyLighting);
            }
            s.material = {
                m.kd[0] * pulse, m.kd[1] * pulse, m.kd[2] * pulse, diff_alpha,  // Diffuse
                m.ka[0],         m.ka[1],         m.ka[2],         1.0f,        // Ambient
                m.ks[0],         m.ks[1],         m.ks[2],         1.0f,        // Specular
                m.kd[0] * emission, m.kd[1] * emission, m.kd[2] * emission, 1.0f,
                m.power,
            };

            // modModel::Draw(shader_container, unk0, bucket=b, arg4=0, lod=0) (__thiscall ret 0x14)
            ctx.ecx = model_va;
            ctx.esp -= 4u; kernel::W32(ctx.esp, 0u);                      // lod
            ctx.esp -= 4u; kernel::W32(ctx.esp, 0u);                      // arg4
            ctx.esp -= 4u; kernel::W32(ctx.esp, b);                       // bucket
            ctx.esp -= 4u; kernel::W32(ctx.esp, 0u);                      // unk
            ctx.esp -= 4u; kernel::W32(ctx.esp, g_guest.shader_ctn_va);   // shader_container
            ctx.esp -= 4u; kernel::W32(ctx.esp, kFakeRetAddr);
            sub_000DD550(ctx, base);
        }
    }

    // SetWorldMatrix also updates guest shader constants outside gpu::State.
    if (car) {
        std::memcpy(base + g_guest.world_mtx_va, saved_pipeline.data(), sizeof(saved_pipeline));
        ctx.esp -= 8u;
        kernel::W32(ctx.esp + 4u, g_guest.world_mtx_va);
        kernel::W32(ctx.esp, kFakeRetAddr);
        sub_000E32A0(ctx, base);
        ctx.esp += 4u;
        std::memcpy(base + 0x005597D8u, saved_device.data(), sizeof(saved_device));
    }
    // Restore prior D3D8 state cleanly.
    if (safe_mem::CanAccess(0x00507BA4u, 4u)) kernel::W32(0x00507BA4u, saved_sh_bits);
    if (saved_ps) d3d_sync::LoadPixelShaderIntoState(s, saved_ps);
    s.material = saved_material;
    s.transforms[256] = saved_world;
    s.lights[0] = saved_light0;
    s.light_enable = saved_l_en;
    s.simple[gpu::kMBlendEnable >> 2] = saved_blend;
    s.simple[gpu::kMAlphaTestEnable >> 2] = saved_atest;
    s.simple[gpu::kMZWriteEnable >> 2] = saved_zwrite;
    s.simple[gpu::kMZFunc >> 2] = saved_zfunc;
    s.simple[gpu::kMColorWriteEnable >> 2] = saved_cwrite;
    d3d_sync::ApplyTextureStageState(s, 0u, gpu::kTssColorOp, saved_tss0_cop);
    d3d_sync::ApplyTextureStageState(s, 0u, gpu::kTssAlphaOp, saved_tss0_aop);
    d3d_sync::ApplyTextureStageState(s, 1u, gpu::kTssColorOp, saved_tss1_cop);
    d3d_sync::ApplyTextureStageState(s, 1u, gpu::kTssAlphaOp, saved_tss1_aop);
    gpu::MarkStateDirty(gpu::kDirtyLighting | gpu::kDirtyTransformW | gpu::kDirtySimple | gpu::kDirtyRsTss);
    d3d_sync::ApplyRenderState(s, gpu::kRsLighting, saved_lighting);
    d3d_sync::ApplyRenderState(s, gpu::kRsSpecularEnable, saved_spec);
    d3d_sync::ApplyRenderState(s, gpu::kRsNormalizeNormals, saved_norm);
    d3d_sync::ApplyRenderState(s, gpu::kRsCullMode, saved_cull);
    d3d_sync::ApplyRenderState(s, gpu::kRsZEnable, saved_zen);
    d3d_sync::ApplyRenderState(s, gpu::kRsStencilEnable, saved_sten);
    d3d_sync::ApplyRenderState(s, gpu::kRsFogEnable, saved_fog);
    d3d_sync::ApplyRenderState(s, gpu::kRsFillMode, saved_fill);
    d3d_sync::ApplyRenderState(s, gpu::kRsColorVertex, saved_cvtx);
    d3d_sync::ApplyRenderState(s, gpu::kRsDiffuseMaterialSource, saved_dsrc);
    d3d_sync::ApplyRenderState(s, gpu::kRsAmbientMaterialSource, saved_asrc);
    d3d_sync::ApplyRenderState(s, gpu::kRsSpecularMaterialSource, saved_ssrc);
    d3d_sync::ApplyRenderState(s, gpu::kRsEmissiveMaterialSource, saved_esrc);
    d3d_sync::ApplyRenderState(s, gpu::kRsAmbient, saved_amb);

    ctx.ebx = saved_ebx;
    ctx.esi = saved_esi;
    ctx.edi = saved_edi;
    ctx.ebp = saved_ebp;
    return true;
}

void RenderNativeModMeshes(X86Context& ctx, uint8_t* base) {
    RenderMeshes(ctx, base, nullptr);
    media::Render();
}

#ifndef MC3DR_MOD_HOST_TEST
bool DrawCarParts(const X86Context& caller, uint8_t* base, const std::vector<CarPart>& parts) {
    if (parts.empty() || caller.esp < 0x4100u || !safe_mem::CanAccess(caller.esp - 0x4100u, 0x4100u) ||
        !safe_mem::CanAccess(0x00507BB0u, sizeof(Matrix34)) || !safe_mem::CanAccess(0x005597D8u, 64)) return false;
    X86Context ctx = caller;
    ctx.esp = (ctx.esp - 128u) & ~15u;
    return RenderMeshes(ctx, base, &parts);
}
#endif

}  // namespace world
}  // namespace mods
}  // namespace game
