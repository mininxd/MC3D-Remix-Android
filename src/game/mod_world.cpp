#include "game/mod_world.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <unordered_map>

#include "core/log.h"

namespace game::mods::world {
namespace {

namespace fs = std::filesystem;

constexpr size_t kMaxObjBytes = 2u << 20;
constexpr size_t kMaxMtlBytes = 128u << 10;
constexpr size_t kMaxVerticesOut = 98304u;

struct MaterialDef {
    float kd[3] = {0.88f, 0.90f, 0.94f};
    float ks[3] = {0.75f, 0.78f, 0.84f};
    float ns = 96.0f;
    float d = 1.0f;
};

struct Vec3f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

std::mutex g_mu;
uint32_t g_next_mesh_id = 1u;
uint32_t g_next_inst_id = 1u;
std::unordered_map<std::string, uint32_t> g_path_to_mesh;
std::unordered_map<uint32_t, std::shared_ptr<const ObjMeshData>> g_meshes;
std::vector<MeshInstance> g_instances;

std::mutex g_cam_mu;
float g_view[16]{};
float g_proj[16]{};
bool g_cam_valid = false;

std::atomic<int32_t> g_bike_nos_bonus{0};

std::string Trim(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

bool IsSafeSingleRel(const std::string& name) {
    return !name.empty() && name.find("..") == std::string::npos &&
           name.find(':') == std::string::npos && name[0] != '/' && name[0] != '\\';
}

void LoadMtlFile(const fs::path& mtl_path, std::unordered_map<std::string, MaterialDef>& out_mats) {
    std::error_code ec;
    if (!fs::is_regular_file(mtl_path, ec) || ec) return;
    const uintmax_t sz = fs::file_size(mtl_path, ec);
    if (ec || sz == 0u || sz > kMaxMtlBytes) return;

    std::ifstream in(mtl_path);
    if (!in) return;

    std::string cur_name;
    MaterialDef cur{};
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream iss(t);
        std::string cmd;
        iss >> cmd;
        if (cmd == "newmtl") {
            if (!cur_name.empty()) out_mats[cur_name] = cur;
            iss >> cur_name;
            cur = MaterialDef{};
        } else if (cmd == "Kd") {
            iss >> cur.kd[0] >> cur.kd[1] >> cur.kd[2];
        } else if (cmd == "Ks") {
            iss >> cur.ks[0] >> cur.ks[1] >> cur.ks[2];
        } else if (cmd == "Ns") {
            iss >> cur.ns;
            cur.ns = std::clamp(cur.ns, 4.0f, 512.0f);
        } else if (cmd == "d") {
            iss >> cur.d;
            cur.d = std::clamp(cur.d, 0.0f, 1.0f);
        }
    }
    if (!cur_name.empty()) out_mats[cur_name] = cur;
}

bool ParseFaceVertex(const std::string& tok, int pos_count, int nrm_count, int& out_vi, int& out_ni) {
    out_vi = -1;
    out_ni = -1;
    if (tok.empty()) return false;
    const size_t s1 = tok.find('/');
    const std::string v_str = (s1 == std::string::npos) ? tok : tok.substr(0, s1);
    if (v_str.empty()) return false;
    int vi = std::atoi(v_str.c_str());
    if (vi > 0) vi -= 1;
    else if (vi < 0) vi = pos_count + vi;
    else return false;
    if (vi < 0 || vi >= pos_count) return false;
    out_vi = vi;

    if (s1 != std::string::npos) {
        const size_t s2 = tok.find('/', s1 + 1);
        if (s2 != std::string::npos && s2 + 1 < tok.size()) {
            const std::string n_str = tok.substr(s2 + 1);
            int ni = std::atoi(n_str.c_str());
            if (ni > 0) ni -= 1;
            else if (ni < 0) ni = nrm_count + ni;
            else ni = -1;
            if (ni >= 0 && ni < nrm_count) out_ni = ni;
        }
    }
    return true;
}

bool ParseObjFromDisk(const fs::path& obj_path, ObjMeshData& out) {
    std::error_code ec;
    if (!fs::is_regular_file(obj_path, ec) || ec) return false;
    const uintmax_t sz = fs::file_size(obj_path, ec);
    if (ec || sz == 0u || sz > kMaxObjBytes) return false;

    std::ifstream in(obj_path);
    if (!in) return false;

    std::vector<Vec3f> positions;
    std::vector<Vec3f> normals;
    std::unordered_map<std::string, MaterialDef> mats;
    MaterialDef active_mat{};
    bool loaded_mtl = false;

    const fs::path parent = obj_path.parent_path();
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t[0] == '#') continue;
        std::istringstream iss(t);
        std::string cmd;
        iss >> cmd;
        if (cmd == "v") {
            Vec3f p{};
            if (iss >> p.x >> p.y >> p.z) {
                positions.push_back(p);
            }
        } else if (cmd == "vn") {
            Vec3f n{};
            if (iss >> n.x >> n.y >> n.z) {
                const float l = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                if (l > 1e-6f) {
                    n.x /= l; n.y /= l; n.z /= l;
                }
                normals.push_back(n);
            }
        } else if (cmd == "mtllib") {
            std::string rel;
            std::getline(iss, rel);
            rel = Trim(rel);
            if (IsSafeSingleRel(rel)) {
                const fs::path mtl_cand = parent / rel;
                if (fs::is_regular_file(mtl_cand, ec)) {
                    LoadMtlFile(mtl_cand, mats);
                    loaded_mtl = true;
                }
            }
            if (!loaded_mtl) {
                fs::path fallback = obj_path;
                fallback.replace_extension(".mtl");
                LoadMtlFile(fallback, mats);
                loaded_mtl = !mats.empty();
            }
        } else if (cmd == "usemtl") {
            std::string mname;
            iss >> mname;
            auto it = mats.find(mname);
            active_mat = (it != mats.end()) ? it->second : MaterialDef{};
        } else if (cmd == "f") {
            std::vector<int> f_v;
            std::vector<int> f_n;
            std::string tok;
            while (iss >> tok) {
                int vi = -1, ni = -1;
                if (ParseFaceVertex(tok, static_cast<int>(positions.size()),
                                    static_cast<int>(normals.size()), vi, ni)) {
                    f_v.push_back(vi);
                    f_n.push_back(ni);
                }
            }
            if (f_v.size() < 3u) continue;
            for (size_t i = 1; i + 1 < f_v.size(); ++i) {
                if (out.vertices.size() + 3u > kMaxVerticesOut) break;
                const int idx[3] = {0, static_cast<int>(i), static_cast<int>(i + 1)};
                const Vec3f& p0 = positions[f_v[idx[0]]];
                const Vec3f& p1 = positions[f_v[idx[1]]];
                const Vec3f& p2 = positions[f_v[idx[2]]];
                const float ax = p1.x - p0.x, ay = p1.y - p0.y, az = p1.z - p0.z;
                const float bx = p2.x - p0.x, by = p2.y - p0.y, bz = p2.z - p0.z;
                float fnx = ay * bz - az * by;
                float fny = az * bx - ax * bz;
                float fnz = ax * by - ay * bx;
                const float fl = std::sqrt(fnx * fnx + fny * fny + fnz * fnz);
                if (fl > 1e-6f) {
                    fnx /= fl; fny /= fl; fnz /= fl;
                } else {
                    fnx = 0.0f; fny = 1.0f; fnz = 0.0f;
                }

                for (int k = 0; k < 3; ++k) {
                    const Vec3f& vp = positions[f_v[idx[k]]];
                    const int ni = f_n[idx[k]];
                    const Vec3f vn = (ni >= 0) ? normals[ni] : Vec3f{fnx, fny, fnz};
                    out.vertices.push_back(ObjVertex{
                        vp.x, vp.y, vp.z,
                        vn.x, vn.y, vn.z,
                        active_mat.kd[0], active_mat.kd[1], active_mat.kd[2], active_mat.d,
                        active_mat.ks[0], active_mat.ks[1], active_mat.ks[2], active_mat.ns,
                    });
                }
            }
        }
    }

    if (out.vertices.empty()) return false;
    float max_r2 = 0.0f;
    for (const auto& v : out.vertices) {
        max_r2 = std::max(max_r2, v.px * v.px + v.py * v.py + v.pz * v.pz);
    }
    out.radius = std::max(0.1f, std::sqrt(max_r2));
    return true;
}

}  // namespace

bool LoadObj(const std::string& obj_path, uint32_t& out_mesh_id) {
    out_mesh_id = 0u;
    if (obj_path.empty()) return false;

    {
        std::lock_guard<std::mutex> lk(g_mu);
        auto it = g_path_to_mesh.find(obj_path);
        if (it != g_path_to_mesh.end()) {
            out_mesh_id = it->second;
            return true;
        }
    }

    auto parsed = std::make_shared<ObjMeshData>();
    if (!ParseObjFromDisk(fs::path(obj_path), *parsed)) {
        LOGW("[WARN] mod_world: failed to load OBJ \"%s\"", obj_path.c_str());
        return false;
    }

    std::lock_guard<std::mutex> lk(g_mu);
    auto it = g_path_to_mesh.find(obj_path);
    if (it != g_path_to_mesh.end()) {
        out_mesh_id = it->second;
        return true;
    }
    const uint32_t id = g_next_mesh_id++;
    parsed->id = id;
    g_meshes[id] = parsed;
    g_path_to_mesh[obj_path] = id;
    out_mesh_id = id;
    LOGI("[OK] mod_world: loaded OBJ \"%s\" (%zu vertices, radius=%.2f)",
         obj_path.c_str(), parsed->vertices.size(), parsed->radius);
    return true;
}

bool SpawnMesh(uint32_t mesh_id, float x, float y, float z, float scale,
               float spin_speed, float bob_amp, int32_t city_id, uint32_t& out_inst_id) {
    out_inst_id = 0u;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(scale)) {
        return false;
    }
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_meshes.find(mesh_id) == g_meshes.end()) return false;
    if (g_instances.size() >= 256u) return false;

    const uint32_t id = g_next_inst_id++;
    g_instances.push_back(MeshInstance{
        id,
        mesh_id,
        x,
        y,
        z,
        std::clamp(scale, 0.05f, 20.0f),
        0.0f,
        std::clamp(spin_speed, -20.0f, 20.0f),
        std::clamp(bob_amp, 0.0f, 5.0f),
        city_id,
        true,
    });
    out_inst_id = id;
    return true;
}

bool SetMeshPos(uint32_t inst_id, float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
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
            return true;
        }
    }
    return false;
}

bool RemoveMesh(uint32_t inst_id) {
    std::lock_guard<std::mutex> lk(g_mu);
    for (auto it = g_instances.begin(); it != g_instances.end(); ++it) {
        if (it->id == inst_id) {
            g_instances.erase(it);
            return true;
        }
    }
    return false;
}

void ClearAll() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        g_instances.clear();
        g_meshes.clear();
        g_path_to_mesh.clear();
    }
    g_bike_nos_bonus.store(0, std::memory_order_relaxed);
}

bool HasVisibleInstances() {
    std::lock_guard<std::mutex> lk(g_mu);
    for (const auto& inst : g_instances) {
        if (inst.visible) return true;
    }
    return false;
}

void SnapshotRenderData(std::vector<MeshInstance>& out_instances,
                        std::vector<std::shared_ptr<const ObjMeshData>>& out_meshes) {
    out_instances.clear();
    out_meshes.clear();
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_instances.empty()) return;

    for (const auto& inst : g_instances) {
        if (!inst.visible) continue;
        auto mit = g_meshes.find(inst.mesh_id);
        if (mit == g_meshes.end() || !mit->second || mit->second->vertices.empty()) continue;
        out_instances.push_back(inst);
        bool have = false;
        for (const auto& existing : out_meshes) {
            if (existing->id == inst.mesh_id) {
                have = true;
                break;
            }
        }
        if (!have) out_meshes.push_back(mit->second);
    }
}

void SetCameraMatrices(const float view[16], const float proj[16]) {
    if (!view || !proj) return;
    std::lock_guard<std::mutex> lk(g_cam_mu);
    std::memcpy(g_view, view, sizeof(g_view));
    std::memcpy(g_proj, proj, sizeof(g_proj));
    g_cam_valid = true;
}

bool GetCameraMatrices(float out_view[16], float out_proj[16]) {
    if (!out_view || !out_proj) return false;
    std::lock_guard<std::mutex> lk(g_cam_mu);
    if (!g_cam_valid) return false;
    std::memcpy(out_view, g_view, sizeof(g_view));
    std::memcpy(out_proj, g_proj, sizeof(g_proj));
    return true;
}

void SetBikeNosBonus(int32_t bonus) {
    g_bike_nos_bonus.store(std::clamp<int32_t>(bonus, 0, 5), std::memory_order_relaxed);
}

int32_t BikeNosBonus() {
    return g_bike_nos_bonus.load(std::memory_order_relaxed);
}

}  // namespace game::mods::world
