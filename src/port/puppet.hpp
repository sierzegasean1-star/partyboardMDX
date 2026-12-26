#pragma once

// Characters that this game has no playable model of: Toad, Boo and Koopa Kid. Their bodies come from somewhere else (the
// hosts on the player's disc, or Mario Party 3), and none of the eight skeletons fits them. So a skeleton is taken and its
// joints are moved to where the new body has its own: all animations turn the joints in the same way as before, and the
// body keeps its proportions.

#include "genie_model.h"
#include "hsf_build.hpp"

namespace partyboard {

enum PuppetRole { PUPPET_HIP, PUPPET_BODY, PUPPET_HEAD, PUPPET_ARM, PUPPET_FOREARM, PUPPET_HAND, PUPPET_FOOT, PUPPET_ROLES };

struct PuppetPoint {
    hsf::Vec3 p, n;
    float weight[2 * PUPPET_ROLES] = {}; // role + PUPPET_ROLES * side, 0 is his right side
};

// A body as it stands where it comes from
struct Puppet {
    std::vector<PuppetPoint> points;
    std::vector<hsf::Face> faces; // the materials count those of paint
    std::vector<std::array<float, 2>> st;
    hsf::Bytes paint; // a model file with the materials and pictures
    hsf::Vec3 head, arm[2], elbow[2], hand[2], foot[2]; // its joints
    double middle = 0; // where its body is from front to back
};

// Where the joints go, for his left side (x > 0), in the game's units: Mario is about 150 high
struct PuppetPlan {
    double size, head, thick; // of everything, of the head and of the arms (from above) next to that
    double wide; // of the body
    std::array<std::array<double, 2>, 4> trunk; // heights: from -> to
    double hipY, bodyY, z;
    hsf::Vec3 headAt, armAt, elbowAt, handAt, legAt, kneeAt, footAt;
    double leg; // how thick his legs are, which his old body doesn't have. 0: none
    hsf::Vec3 legPaint; // they look like the place of the old body that is nearest to this
    double tilt = 0; // degrees that he looks up more, since on boards everybody is seen from above
};

bool puppet_build(const Puppet &puppet, const PuppetPlan &plan, const uint8_t *base, size_t baseSize, hsf::Bytes &out);
// Only his head (for Boo that's all of him), as large as the head in base, which has one joint
bool puppet_head_build(const Puppet &puppet, const uint8_t *base, size_t baseSize, hsf::Bytes &out);
// For drawing pictures of him, with his arms hanging and his head where the genie's is
bool puppet_shape(const Puppet &puppet, double arms, GenieShape &out);

// Toad, Boo and Koopa Kid from the hosts' models on the disc (bguest.bin)
bool puppet_from_disc(int guest, const std::vector<uint8_t> &file, Puppet &out);
const PuppetPlan &puppet_plan(int guest, bool old);

} // namespace partyboard
