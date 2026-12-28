#include "motion.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_map>

#ifdef MOTION_STATS
extern int g_motionStats[8];
#endif

namespace partyboard::n64 {

namespace {
// All of these are in halves of the picture
constexpr float kFar = 0.7f; // what moves further from one picture to the next was put somewhere else
constexpr float kFarOther = 0.25f; // the same for what only looks as if it was the same thing
constexpr float kCut = 0.35f; // if a good part of all things moves so far, the camera did
constexpr float kCutPart = 0.4f;
constexpr int kLongest = 5; // steps. A picture that takes longer comes after loading or such

struct Match {
    int32_t to = -1; // the run of the picture before
    bool sure = false; // it is the same piece, not only one of the same size
};

// How far a run has moved: the mean of the points that can be seen. Negative if there are none.
float distance(const ScenePoint *a, const ScenePoint *b, uint32_t count)
{
    float x = 0, y = 0, wa = 0, wb = 0;
    int n = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (a[i].w <= 0.001f || b[i].w <= 0.001f) continue;
        const float ax = a[i].x / a[i].w, ay = a[i].y / a[i].w, bx = b[i].x / b[i].w, by = b[i].y / b[i].w;
        if ((std::abs(ax) > 1.3f || std::abs(ay) > 1.3f) && (std::abs(bx) > 1.3f || std::abs(by) > 1.3f)) continue;
        x += bx - ax, y += by - ay, wa += a[i].w, wb += b[i].w;
        n++;
    }
    if (n == 0) return -1;
    const float grown = wa > wb ? wa / wb : wb / wa; // much nearer or further away than before
    return std::sqrt(x * x + y * y) / (float)n + (grown > 1.5f ? grown - 1.5f : 0);
}

// The longest row of equal keys in both, in the same order
template <typename Same> void align(int a0, int a1, int b0, int b1, bool sure, std::vector<Match> &out, std::vector<bool> &taken, const Same &same)
{
    const auto pair = [&](int a, int b) {
        out[(size_t)b] = { a, sure };
        taken[(size_t)a] = true;
    };
    while (a0 < a1 && b0 < b1 && same(a0, b0)) pair(a0++, b0++);
    while (a0 < a1 && b0 < b1 && same(a1 - 1, b1 - 1)) pair(--a1, --b1);
    const int n = a1 - a0, m = b1 - b0;
    if (n <= 0 || m <= 0) return;
    if ((int64_t)n * m > 1000000) { // one after the other will do
        int a = a0;
        for (int b = b0; b < b1; b++) {
            for (int k = a; k < a1 && k < a + 64; k++) {
                if (same(k, b)) {
                    pair(k, b);
                    a = k + 1;
                    break;
                }
            }
        }
        return;
    }
    std::vector<uint16_t> best((size_t)(n + 1) * (size_t)(m + 1));
    const auto at = [&](int i, int k) -> uint16_t & { return best[(size_t)i * (size_t)(m + 1) + (size_t)k]; };
    for (int i = n - 1; i >= 0; i--) {
        for (int k = m - 1; k >= 0; k--) at(i, k) = same(a0 + i, b0 + k) ? (uint16_t)(at(i + 1, k + 1) + 1) : std::max(at(i + 1, k), at(i, k + 1));
    }
    for (int i = 0, k = 0; i < n && k < m;) {
        if (same(a0 + i, b0 + k)) pair(a0 + i++, b0 + k++);
        else if (at(i + 1, k) >= at(i, k + 1)) i++;
        else k++;
    }
}
} // namespace

void SceneMotion::step(std::shared_ptr<const Scene> picture)
{
    if (picture == nullptr) {
        clear();
        return;
    }
    m_resting = false;
    m_since++;
    if (m_scene == nullptr || picture->number != m_scene->number) {
        m_before = std::move(m_scene);
        m_scene = std::move(picture);
        m_last = std::move(m_to);
        m_steps = m_since;
        m_at = 0;
        m_since = 0;
        m_start = m_scene->points;
        if (m_before != nullptr && m_steps <= kLongest && m_last.size() == m_before->points.size()) find_way();
        else m_steps = 1;
        m_to = m_start;
        m_before.reset();
    }
    m_from = m_to;
    if (m_at >= m_steps) return;
    m_at++;
    const std::vector<ScenePoint> &end = m_scene->points;
    if (m_at == m_steps) {
        m_to = end;
        return;
    }
    const float part = (float)m_at / (float)m_steps;
    for (size_t i = 0; i < end.size(); i++) {
        const ScenePoint &a = m_start[i], &b = end[i];
        m_to[i] = { a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part, a.w + (b.w - a.w) * part };
    }
}

// For each point of the new picture: where it is in the one before. What wasn't there stands where it is.
void SceneMotion::find_way()
{
    const Scene &now = *m_scene, &old = *m_before;
    if (old.runs.empty() || now.runs.empty()) return;
    const std::vector<SceneRun> &a = old.runs, &b = now.runs;
    std::vector<Match> match(b.size());
    std::vector<bool> taken(a.size());
    align(0, (int)a.size(), 0, (int)b.size(), true, match, taken, [&](int i, int k) { return a[(size_t)i].key == b[(size_t)k].key && a[(size_t)i].count == b[(size_t)k].count; });
    // Between those: what the program writes anew for every picture has another address each time
    for (int k = 0, last = -1; k < (int)b.size();) {
        if (match[(size_t)k].to >= 0) {
            last = match[(size_t)k++].to;
            continue;
        }
        int end = k;
        while (end < (int)b.size() && match[(size_t)end].to < 0) end++;
        const int until = end < (int)b.size() ? match[(size_t)end].to : (int)a.size();
        align(last + 1, until, k, end, false, match, taken, [&](int i, int j) {
            return !taken[(size_t)i] && a[(size_t)i].kind == b[(size_t)j].kind && a[(size_t)i].count == b[(size_t)j].count;
        });
        k = end;
    }

    // Several things that look the same may have changed their order: then each belongs to the nearest one
    const auto way = [&](int i, int k) { return distance(&m_last[a[(size_t)i].first], &now.points[b[(size_t)k].first], b[(size_t)k].count); };
    std::unordered_map<uint64_t, std::pair<std::vector<int>, std::vector<int>>> same;
    for (int k = 0; k < (int)b.size(); k++) same[b[(size_t)k].key].second.push_back(k);
    for (int i = 0; i < (int)a.size(); i++) {
        if (const auto it = same.find(a[(size_t)i].key); it != same.end() && a[(size_t)i].count == b[(size_t)it->second.second[0]].count) it->second.first.push_back(i);
    }
    for (auto &[key, group] : same) {
        const auto &[was, is] = group;
        if (was.empty() || (was.size() == 1 && is.size() == 1) || was.size() * is.size() > 4096) continue;
        float sum = 0;
        bool all = true;
        for (const int k : is) {
            if (match[(size_t)k].to < 0) all = false;
            else sum += std::max(way(match[(size_t)k].to, k), 0.0f);
        }
        if (all && sum < 0.02f * (float)is.size()) continue;
        struct Pair { float far; int i, k; };
        std::vector<Pair> pairs;
        for (const int k : is) {
            for (const int i : was) {
                if (const float d = way(i, k); d >= 0 && d < kFarOther) pairs.push_back({ d, i, k });
            }
        }
        std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &x, const Pair &y) { return x.far < y.far; });
        std::unordered_map<int, int> chosen, used;
        float other = 0;
        for (const Pair &p : pairs) {
            if (chosen.count(p.k) || used.count(p.i)) continue;
            chosen[p.k] = p.i;
            used[p.i] = p.k;
            other += p.far;
        }
        if (all && (chosen.size() < is.size() || other > sum * 0.6f)) continue;
        for (const int k : is) match[(size_t)k] = { chosen.count(k) ? chosen[k] : -1, true };
    }

    // Did the camera go somewhere else?
    std::vector<float> far(b.size(), -1);
    int seen = 0, jumped = 0;
    for (size_t k = 0; k < b.size(); k++) {
        if (match[k].to < 0) continue;
        far[k] = way(match[k].to, (int)k);
        if (far[k] < 0) continue;
        seen++;
        if (far[k] > kCut) jumped++;
    }
#ifdef MOTION_STATS
    g_motionStats[0]++;
    if (seen > 0 && (float)jumped > (float)seen * kCutPart) g_motionStats[1]++;
#endif
    if (seen > 0 && (float)jumped > (float)seen * kCutPart) return;

    // Pieces that hang together either move together or not at all, or their triangles would become long splinters
    std::vector<int32_t> group(b.size());
    std::iota(group.begin(), group.end(), 0);
    const auto of = [&](int32_t k) {
        while (group[(size_t)k] != k) k = group[(size_t)k] = group[(size_t)group[(size_t)k]];
        return k;
    };
    std::vector<int32_t> owner(now.points.size());
    for (size_t k = 0; k < b.size(); k++) std::fill_n(owner.begin() + b[k].first, b[k].count, (int32_t)k);
    for (const SceneDraw &d : now.draws) {
        for (uint32_t i = d.first; i + 2 < d.first + d.count; i += 3) {
            const int32_t x = of(owner[now.vertices[i].point]), y = of(owner[now.vertices[i + 1].point]);
            if (x != y) group[(size_t)y] = x;
            const int32_t z = of(owner[now.vertices[i + 2].point]), w = of(x);
            if (z != w) group[(size_t)z] = w;
        }
    }
    std::vector<bool> still(b.size());
    for (size_t k = 0; k < b.size(); k++) {
        if (match[k].to < 0 || far[k] > (match[k].sure ? kFar : kFarOther)) still[(size_t)of((int32_t)k)] = true;
    }
#ifdef MOTION_STATS
    for (size_t k = 0; k < b.size(); k++) {
        g_motionStats[2]++;
        g_motionStats[3] += match[k].to < 0;
        g_motionStats[4] += match[k].to >= 0 && !match[k].sure;
        g_motionStats[5] += match[k].to >= 0 && far[k] > (match[k].sure ? kFar : kFarOther);
        g_motionStats[6] += still[(size_t)of((int32_t)k)];
    }
#endif
    for (size_t k = 0; k < b.size(); k++) {
        if (!still[(size_t)of((int32_t)k)]) std::copy_n(m_last.begin() + a[(size_t)match[k].to].first, b[k].count, m_start.begin() + b[k].first);
    }

    std::vector<bool> torn(b.size());
    bool any = false;
    // Somebody who turns around at once would become very thin on the way: the points of both sides change places
    struct Shape { double n, x, y, u, v, xx, yy, uu, vv, xu, yv; };
    std::vector<Shape> shapes(b.size());
    for (size_t k = 0; k < b.size(); k++) {
        const auto g = (size_t)of((int32_t)k);
        if (still[g]) continue;
        Shape &t = shapes[g];
        for (uint32_t i = b[k].first; i < b[k].first + b[k].count; i++) {
            const ScenePoint &was = m_start[i], &is = now.points[i];
            if (was.w <= 0.001f || is.w <= 0.001f) continue;
            const double x = was.x / was.w, y = was.y / was.w, u = is.x / is.w, v = is.y / is.w;
            t.n++, t.x += x, t.y += y, t.u += u, t.v += v;
            t.xx += x * x, t.yy += y * y, t.uu += u * u, t.vv += v * v, t.xu += x * u, t.yv += y * v;
        }
    }
    for (size_t g = 0; g < b.size(); g++) {
        const Shape &t = shapes[g];
        if (t.n < 3) continue;
        const auto turned = [&](double sx, double su, double sxx, double suu, double sxu) {
            const double a2 = sxx / t.n - sx * sx / (t.n * t.n), b2 = suu / t.n - su * su / (t.n * t.n), both = sxu / t.n - sx * su / (t.n * t.n);
            return a2 + b2 > 2e-5 && both < 0.1 * (a2 + b2);
        };
        if (turned(t.x, t.u, t.xx, t.uu, t.xu) || turned(t.y, t.v, t.yy, t.vv, t.yv)) torn[g] = any = true;
    }

    // Whatever was put together wrongly after all: a triangle that is longer on its way than before and after it
    const auto length = [](const ScenePoint &x, const ScenePoint &y) { return std::max(std::abs(x.x / x.w - y.x / y.w), std::abs(x.y / x.w - y.y / y.w)); };
    for (const SceneDraw &d : now.draws) {
        for (uint32_t i = d.first; i + 2 < d.first + d.count; i += 3) {
            const auto g = (size_t)of(owner[now.vertices[i].point]);
            if (still[g] || torn[g]) continue;
            ScenePoint was[3], is[3], half[3];
            bool front = true;
            for (uint32_t k = 0; k < 3; k++) {
                was[k] = m_start[now.vertices[i + k].point];
                is[k] = now.points[now.vertices[i + k].point];
                half[k] = { was[k].x + is[k].x, was[k].y + is[k].y, was[k].w + is[k].w };
                front &= was[k].w > 0.001f && is[k].w > 0.001f;
            }
            for (int k = 0; k < 3 && front; k++) {
                const int j = (k + 1) % 3;
                if (length(half[k], half[j]) > std::max(length(was[k], was[j]), length(is[k], is[j])) * 1.25f + 0.02f) torn[g] = any = true;
            }
        }
    }
#ifdef MOTION_STATS
    for (size_t k = 0; k < b.size(); k++) g_motionStats[7] += torn[(size_t)of((int32_t)k)];
#endif
    for (size_t k = 0; k < b.size() && any; k++) {
        if (torn[(size_t)of((int32_t)k)]) std::copy_n(now.points.begin() + b[k].first, b[k].count, m_start.begin() + b[k].first);
    }
}

} // namespace partyboard::n64
