#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace we {

struct MdlVertex {
    float pos[3];
    float uv[2];
    uint32_t boneIndices[4];
    float boneWeights[4];
};

struct MdlBone {
    std::string name;
    int32_t parent = -1;
    std::array<float, 16> localMat{};    // column-major bind-pose local matrix
    std::array<float, 16> invBindWorld{}; // column-major inverse world bind-pose matrix
    float bindPos[3]{0, 0, 0};
    float bindEuler[3]{0, 0, 0};
    float bindScale[3]{1, 1, 1};
};

struct MdlBoneFrame {
    float pos[3];
    float euler[3];
    float scale[3];
};

struct MdlAnimation {
    uint32_t id = 0;
    std::string name;
    std::string mode; // "loop", "mirror", "single"
    float fps = 30.0f;
    uint32_t numFrames = 0;
    std::vector<std::vector<MdlBoneFrame>> boneFrames; // [boneIdx][frameIdx]
};

struct MdlModel {
    std::string materialPath;
    std::vector<MdlVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<MdlBone> bones;
    std::vector<MdlAnimation> animations;
};

struct AnimationLayerDef {
    uint32_t animationId = 0;
    bool visible = true;
    bool additive = false;
    float blend = 1.0f;
    float rate = 1.0f;
};

bool loadMdlFile(const std::filesystem::path& path, MdlModel& outModel, std::string& errOut);

// Evaluates blended/additive animation layers and outputs column-major skinning matrices (16 floats per bone)
void evaluateMdlSkinning(
    const MdlModel& model,
    const std::vector<AnimationLayerDef>& layers,
    double timeSec,
    std::vector<std::array<float, 16>>& outSkinMats);

} // namespace we
