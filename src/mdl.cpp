#include "mdl.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>

namespace we {

namespace {

using Mat4 = std::array<float, 16>; // column-major: m[col*4 + row]

Mat4 mat4Identity() {
    Mat4 m{};
    m[0] = m[5] = m[10] = m[15] = 1.0f;
    return m;
}

Mat4 mat4Mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            r[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    return r;
}

Mat4 mat4Inverse(const Mat4& m) {
    // General 4x4 matrix inverse (column-major)
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
             m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
             m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
              m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];

    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
             m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
             m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];

    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
             m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
             m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
              m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];

    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
             m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
              m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::abs(det) < 1e-8f) return mat4Identity();
    float invDet = 1.0f / det;
    Mat4 out;
    for (int i = 0; i < 16; ++i) out[i] = inv[i] * invDet;
    return out;
}

// Build column-major TRS matrix: T * Rz * Ry * Rx * S
Mat4 mat4FromTRS(const float pos[3], const float euler[3], const float scale[3]) {
    float cx = std::cos(euler[0]), sx = std::sin(euler[0]);
    float cy = std::cos(euler[1]), sy = std::sin(euler[1]);
    float cz = std::cos(euler[2]), sz = std::sin(euler[2]);

    // R = Rz * Ry * Rx
    float r00 = cz * cy;
    float r01 = cz * sy * sx - sz * cx;
    float r02 = cz * sy * cx + sz * sx;

    float r10 = sz * cy;
    float r11 = sz * sy * sx + cz * cx;
    float r12 = sz * sy * cx - cz * sx;

    float r20 = -sy;
    float r21 = cy * sx;
    float r22 = cy * cx;

    Mat4 m{};
    m[0] = r00 * scale[0]; m[1] = r10 * scale[0]; m[2] = r20 * scale[0]; m[3] = 0.0f;
    m[4] = r01 * scale[1]; m[5] = r11 * scale[1]; m[6] = r21 * scale[1]; m[7] = 0.0f;
    m[8] = r02 * scale[2]; m[9] = r12 * scale[2]; m[10] = r22 * scale[2]; m[11] = 0.0f;
    m[12] = pos[0];        m[13] = pos[1];        m[14] = pos[2];        m[15] = 1.0f;
    return m;
}

void decomposeBindMat(const Mat4& m, float pos[3], float euler[3], float scale[3]) {
    pos[0] = m[12]; pos[1] = m[13]; pos[2] = m[14];
    scale[0] = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    scale[1] = std::sqrt(m[4] * m[4] + m[5] * m[5] + m[6] * m[6]);
    scale[2] = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
    if (scale[0] < 1e-6f) scale[0] = 1.0f;
    if (scale[1] < 1e-6f) scale[1] = 1.0f;
    if (scale[2] < 1e-6f) scale[2] = 1.0f;
    float r00 = m[0] / scale[0], r10 = m[1] / scale[0], r20 = m[2] / scale[0];
    float r21 = m[6] / scale[1], r22 = m[10] / scale[2];
    euler[1] = std::asin(std::clamp(-r20, -1.0f, 1.0f));
    euler[0] = std::atan2(r21, r22);
    euler[2] = std::atan2(r10, r00);
}

struct BinReader {
    const uint8_t* data;
    size_t size;
    size_t pos = 0;

    bool ok(size_t n) const { return pos + n <= size; }
    template <typename T>
    bool read(T& out) {
        if (!ok(sizeof(T))) return false;
        std::memcpy(&out, data + pos, sizeof(T));
        pos += sizeof(T);
        return true;
    }
    bool readStr(std::string& out) {
        size_t start = pos;
        while (pos < size && data[pos] != 0) ++pos;
        if (pos >= size) return false;
        out.assign(reinterpret_cast<const char*>(data + start), pos - start);
        ++pos; // skip null
        return true;
    }
    size_t findTag(const char* tag, size_t from) const {
        size_t tlen = std::strlen(tag);
        if (from + tlen > size) return std::string::npos;
        for (size_t i = from; i + tlen <= size; ++i) {
            if (std::memcmp(data + i, tag, tlen) == 0) return i;
        }
        return std::string::npos;
    }
};

} // namespace

bool loadMdlFile(const std::filesystem::path& path, MdlModel& outModel, std::string& errOut) {
    outModel = MdlModel{};
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        errOut = "Cannot open MDL file: " + path.string();
        return false;
    }
    std::streamsize sz = ifs.tellg();
    if (sz < 32) {
        errOut = "MDL file too small: " + path.string();
        return false;
    }
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf((size_t)sz);
    if (!ifs.read(reinterpret_cast<char*>(buf.data()), sz)) {
        errOut = "Failed to read MDL file: " + path.string();
        return false;
    }

    BinReader r{buf.data(), buf.size(), 0};

    // 1. Parse MDLV section
    std::string magic;
    if (!r.readStr(magic) || magic.rfind("MDLV", 0) != 0) {
        errOut = "Invalid MDLV header: " + magic;
        return false;
    }
    int mdlvVer = 0;
    try { mdlvVer = std::stoi(magic.substr(4)); } catch (...) {}

    uint32_t mdlFlag = 0, unk1 = 0, matCount = 0;
    if (!r.read(mdlFlag) || !r.read(unk1) || !r.read(matCount)) {
        errOut = "Truncated MDLV header";
        return false;
    }

    // Read first submesh (most 2D puppets and simple 3D meshes have 1 material/submesh)
    std::string matName;
    if (!r.readStr(matName)) {
        errOut = "Truncated MDLV material name";
        return false;
    }
    outModel.materialPath = matName;

    // MDLV0021+ stores 28 bytes (flags + 6-float AABB) between material name and vertex flags;
    // older MDLV0016 stores only 4 bytes.
    size_t preVertexSkip = (mdlvVer >= 21) ? 28 : 4;
    if (!r.ok(preVertexSkip)) {
        errOut = "Truncated MDLV pre-vertex header";
        return false;
    }
    r.pos += preVertexSkip;

    uint32_t vflags = 0, vbytes = 0;
    if (!r.read(vflags) || !r.read(vbytes) || !r.ok(vbytes)) {
        errOut = "Truncated MDLV vertex buffer";
        return false;
    }

    // Determine vertex stride from vflags:
    // Bit 0 (0x1): pos (3f = 12B)
    // Bit 1 (0x2): normal (3f = 12B)
    // Bit 2 (0x4): tangent (4f = 16B)
    // Bit 3 (0x8): uv (2f = 8B)
    // Bits 0x1800000: boneIndices (4u = 16B) + boneWeights (4f = 16B)
    bool hasPos = (vflags & 0x1) != 0;
    bool hasNormal = (vflags & 0x2) != 0;
    bool hasTangent = (vflags & 0x4) != 0;
    bool hasUv = (vflags & 0x8) != 0;
    bool hasBones = (vflags & 0x1800000) != 0;

    size_t stride = 0;
    if (hasPos) stride += 12;
    if (hasNormal) stride += 12;
    if (hasTangent) stride += 16;
    if (hasBones) stride += 32;
    if (hasUv) stride += 8;

    if (stride == 0 || (vbytes % stride) != 0) {
        // Fallback detection for common strides (80 or 52 or 20)
        if (vbytes % 80 == 0) { stride = 80; hasPos = hasNormal = hasTangent = hasBones = hasUv = true; }
        else if (vbytes % 52 == 0) { stride = 52; hasPos = hasBones = hasUv = true; hasNormal = hasTangent = false; }
        else if (vbytes % 20 == 0) { stride = 20; hasPos = hasUv = true; hasNormal = hasTangent = hasBones = false; }
        else {
            errOut = "Unsupported MDLV vertex stride (vflags=" + std::to_string(vflags) + ", vbytes=" + std::to_string(vbytes) + ")";
            return false;
        }
    }

    size_t vcount = vbytes / stride;
    outModel.vertices.resize(vcount);
    size_t vStart = r.pos;
    for (size_t i = 0; i < vcount; ++i) {
        BinReader vr{buf.data() + vStart + i * stride, stride, 0};
        MdlVertex& v = outModel.vertices[i];
        v = MdlVertex{};
        v.boneWeights[0] = 1.0f;

        if (hasPos) { vr.read(v.pos[0]); vr.read(v.pos[1]); vr.read(v.pos[2]); }
        if (hasNormal) vr.pos += 12;
        if (hasTangent) vr.pos += 16;
        if (hasBones) {
            for (int k = 0; k < 4; ++k) vr.read(v.boneIndices[k]);
            for (int k = 0; k < 4; ++k) vr.read(v.boneWeights[k]);
        }
        if (hasUv) {
            vr.read(v.uv[0]);
            vr.read(v.uv[1]);
            v.uv[1] = 1.0f - v.uv[1]; // Match vertically flipped OpenGL texture space
        }
    }
    r.pos = vStart + vbytes;

    uint32_t ibytes = 0;
    if (!r.read(ibytes) || !r.ok(ibytes)) {
        errOut = "Truncated MDLV index buffer";
        return false;
    }
    if (vcount > 65535 && (ibytes % 4) == 0) {
        size_t icount = ibytes / 4;
        outModel.indices.resize(icount);
        std::memcpy(outModel.indices.data(), buf.data() + r.pos, icount * sizeof(uint32_t));
    } else {
        size_t icount = ibytes / 2;
        outModel.indices.resize(icount);
        const uint16_t* idx16 = reinterpret_cast<const uint16_t*>(buf.data() + r.pos);
        for (size_t i = 0; i < icount; ++i) {
            outModel.indices[i] = idx16[i];
        }
    }
    r.pos += ibytes;

    // 2. Parse MDLS (skeleton)
    size_t mdlsPos = r.findTag("MDLS", r.pos);
    if (mdlsPos != std::string::npos) {
        r.pos = mdlsPos;
        std::string smagic;
        uint32_t sEnd = 0, boneCount = 0;
        if (r.readStr(smagic) && r.read(sEnd) && r.read(boneCount) && boneCount <= 512) {
            int mdlsVer = 0;
            try { mdlsVer = std::stoi(smagic.substr(4)); } catch (...) {}

            outModel.bones.resize(boneCount);
            for (uint32_t bi = 0; bi < boneCount; ++bi) {
                MdlBone& b = outModel.bones[bi];
                uint32_t bUnk = 0, mSize = 0;
                if (!r.readStr(b.name) || !r.read(bUnk) || !r.read(b.parent) || !r.read(mSize)) break;
                if (mSize == 64 && r.ok(64)) {
                    std::memcpy(b.localMat.data(), buf.data() + r.pos, 64);
                    r.pos += 64;
                } else if (r.ok(mSize)) {
                    b.localMat = mat4Identity();
                    r.pos += mSize;
                }
                if (mdlsVer >= 2) {
                    std::string constraintsJson;
                    r.readStr(constraintsJson);
                }
                decomposeBindMat(b.localMat, b.bindPos, b.bindEuler, b.bindScale);
            }

            // Precompute world bind-pose & inverse bind-pose matrices
            std::vector<Mat4> bindWorld(boneCount, mat4Identity());
            for (uint32_t bi = 0; bi < boneCount; ++bi) {
                int32_t par = outModel.bones[bi].parent;
                if (par >= 0 && (uint32_t)par < bi) {
                    bindWorld[bi] = mat4Mul(bindWorld[par], outModel.bones[bi].localMat);
                } else {
                    bindWorld[bi] = outModel.bones[bi].localMat;
                }
                outModel.bones[bi].invBindWorld = mat4Inverse(bindWorld[bi]);
            }
        }
    }

    // 3. Parse MDLA (skeletal animations)
    size_t mdlaPos = r.findTag("MDLA", mdlsPos != std::string::npos ? mdlsPos : r.pos);
    if (mdlaPos != std::string::npos) {
        r.pos = mdlaPos;
        std::string amagic;
        uint32_t aEnd = 0, animCount = 0;
        if (r.readStr(amagic) && r.read(aEnd) && r.read(animCount) && animCount <= 128) {
            int mdlaVer = 0;
            try { mdlaVer = std::stoi(amagic.substr(4)); } catch (...) {}
            size_t trailerBytes = (mdlaVer >= 6) ? 35 : (mdlaVer >= 3 ? 8 : 0);

            for (uint32_t ai = 0; ai < animCount; ++ai) {
                MdlAnimation anim;
                uint32_t unk0 = 0, unk1 = 0, numBones = 0;
                if (!r.read(anim.id) || !r.read(unk0) || !r.readStr(anim.name) || !r.readStr(anim.mode)) break;
                if (!r.read(anim.fps) || !r.read(anim.numFrames) || !r.read(unk1) || !r.read(numBones)) break;
                if (numBones > 512) break;

                anim.boneFrames.resize(numBones);
                bool okBones = true;
                for (uint32_t bi = 0; bi < numBones; ++bi) {
                    uint32_t unkb = 0, fbytes = 0;
                    if (!r.read(unkb) || !r.read(fbytes) || !r.ok(fbytes)) { okBones = false; break; }
                    size_t fcount = fbytes / sizeof(MdlBoneFrame);
                    anim.boneFrames[bi].resize(fcount);
                    if (fcount > 0) {
                        std::memcpy(anim.boneFrames[bi].data(), buf.data() + r.pos, fcount * sizeof(MdlBoneFrame));
                    }
                    r.pos += fbytes;
                }
                if (!okBones) break;
                outModel.animations.push_back(std::move(anim));

                if (r.ok(trailerBytes)) r.pos += trailerBytes;
            }
        }
    }

    (void)mdlvVer;
    std::cout << "[MDL] Loaded " << path.filename() << ": "
              << outModel.vertices.size() << " verts, "
              << (outModel.indices.size() / 3) << " tris, "
              << outModel.bones.size() << " bones, "
              << outModel.animations.size() << " anims\n";
    return true;
}

void evaluateMdlSkinning(
    const MdlModel& model,
    const std::vector<AnimationLayerDef>& layers,
    double timeSec,
    std::vector<std::array<float, 16>>& outSkinMats)
{
    const size_t nb = model.bones.size();
    outSkinMats.assign(nb, mat4Identity());
    if (nb == 0) return;

    // Start from bind-pose TRS for every bone
    struct BoneTRS {
        float pos[3];
        float euler[3];
        float scale[3];
    };
    std::vector<BoneTRS> pose(nb);
    for (size_t i = 0; i < nb; ++i) {
        for (int k = 0; k < 3; ++k) {
            pose[i].pos[k] = model.bones[i].bindPos[k];
            pose[i].euler[k] = model.bones[i].bindEuler[k];
            pose[i].scale[k] = model.bones[i].bindScale[k];
        }
    }

    // Apply each visible animation layer
    for (const auto& layer : layers) {
        if (!layer.visible || layer.blend <= 0.0001f) continue;

        const MdlAnimation* anim = nullptr;
        for (const auto& a : model.animations) {
            if (a.id == layer.animationId) { anim = &a; break; }
        }
        if (!anim || anim->numFrames == 0 || anim->boneFrames.empty()) continue;

        double totalFrames = std::max(1.0, (double)anim->numFrames);
        double f = std::fmod(std::max(0.0, timeSec * anim->fps * layer.rate), totalFrames);
        if (anim->mode == "mirror") {
            double cycle = std::fmod(std::max(0.0, timeSec * anim->fps * layer.rate), totalFrames * 2.0);
            f = (cycle <= totalFrames) ? cycle : (totalFrames * 2.0 - cycle);
        }
        size_t f0 = (size_t)std::floor(f);
        float frac = (float)(f - (double)f0);

        float w = std::clamp(layer.blend, 0.0f, 1.0f);
        size_t boneLimit = std::min(nb, anim->boneFrames.size());
        for (size_t bi = 0; bi < boneLimit; ++bi) {
            const auto& frames = anim->boneFrames[bi];
            if (frames.empty()) continue;
            size_t i0 = std::min(f0, frames.size() - 1);
            size_t i1 = (i0 + 1 < frames.size()) ? (i0 + 1) : 0;
            const auto& a0 = frames[i0];
            const auto& a1 = frames[i1];

            float sp[3], se[3], ss[3];
            for (int k = 0; k < 3; ++k) {
                sp[k] = a0.pos[k] + (a1.pos[k] - a0.pos[k]) * frac;
                se[k] = a0.euler[k] + (a1.euler[k] - a0.euler[k]) * frac;
                ss[k] = a0.scale[k] + (a1.scale[k] - a0.scale[k]) * frac;
            }

            if (layer.additive) {
                const auto& ref = frames[0];
                for (int k = 0; k < 3; ++k) {
                    pose[bi].pos[k] += (sp[k] - ref.pos[k]) * w;
                    pose[bi].euler[k] += (se[k] - ref.euler[k]) * w;
                    float refS = (std::abs(ref.scale[k]) > 1e-5f) ? ref.scale[k] : 1.0f;
                    pose[bi].scale[k] *= 1.0f + (ss[k] / refS - 1.0f) * w;
                }
            } else {
                for (int k = 0; k < 3; ++k) {
                    pose[bi].pos[k] = pose[bi].pos[k] * (1.0f - w) + sp[k] * w;
                    pose[bi].euler[k] = pose[bi].euler[k] * (1.0f - w) + se[k] * w;
                    pose[bi].scale[k] = pose[bi].scale[k] * (1.0f - w) + ss[k] * w;
                }
            }
        }
    }

    // Forward kinematics -> world animated matrix -> skinning matrix
    std::vector<Mat4> animWorld(nb, mat4Identity());
    for (size_t i = 0; i < nb; ++i) {
        Mat4 local = mat4FromTRS(pose[i].pos, pose[i].euler, pose[i].scale);
        int32_t par = model.bones[i].parent;
        if (par >= 0 && (size_t)par < i) {
            animWorld[i] = mat4Mul(animWorld[par], local);
        } else {
            animWorld[i] = local;
        }
        outSkinMats[i] = mat4Mul(animWorld[i], model.bones[i].invBindWorld);
    }
}

} // namespace we
