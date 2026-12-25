#include "hsf_build.hpp"

#include <algorithm>

namespace partyboard::hsf {

namespace {

Bytes cat(const Bytes &head, const Bytes &data) { Bytes r = head; put(r, data); return r; }

} // namespace

int root_joint(const Model &c)
{
    for (uint32_t i = 0; i < c.num[OBJECT]; i++) {
        const uint32_t type = rd32(c.entry(OBJECT, i) + O_TYPE);
        if (rd32(c.entry(OBJECT, i) + O_PARENT) == 0xffffffff && type != 7 && type != 8) return (int)i;
    }
    return -1;
}

bool assemble(const Model &c, const Model &g, int root, std::vector<Mesh> &meshes, float size, const std::string &name, Bytes &out)
{
    for (Mesh &m : meshes) {
        if (m.points.empty() || m.points.size() > 32000 || m.st.size() > 32000) return false;
        // Vertices with the same ties next to each other, faces with the same material too
        std::vector<int> order(m.points.size()), place(m.points.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { 
            const Tie &x = m.points[a].t, &y = m.points[b].t;
            bool dx = x.a != x.b, dy = y.a != y.b;
            return dx != dy ? !dx : x < y;
        });
        std::vector<Point> points;
        for (size_t i = 0; i < order.size(); i++) {
            place[order[i]] = (int)i;
            points.push_back(m.points[order[i]]);
        }
        m.points.swap(points);
        for (Face &f : m.faces) {
            for (int j = 0; j < f.count; j++) f.c[j].point = place[f.c[j].point];
        }
        std::stable_sort(m.faces.begin(), m.faces.end(), [](const Face &a, const Face &b) { return a.mat != b.mat ? a.mat < b.mat : a.count < b.count; });
    }

    // ---- The new file: the character's, with the genie's things behind them --------------------------------
    Bytes head[SECTIONS], data[SECTIONS], strings, symbols;
    strings.assign(c.b + c.ofs[STRING], c.b + std::min<size_t>(c.size, c.end[STRING]));
    if (strings.empty() || strings.back()) strings.push_back(0);
    auto string = [&](const std::string &s) {
        uint32_t at = (uint32_t)strings.size();
        strings.insert(strings.end(), s.begin(), s.end());
        strings.push_back(0);
        return at;
    };
    symbols.assign(c.entry(SYMBOL, 0), c.entry(SYMBOL, c.num[SYMBOL]));
    const uint32_t symbolBase = c.num[SYMBOL];
    symbols.insert(symbols.end(), g.entry(SYMBOL, 0), g.entry(SYMBOL, g.num[SYMBOL]));
    for (int s : { SCENE, COLOR, MATERIAL, ATTRIBUTE, VERTEX, NORMAL, ST, FACE, OBJECT, BITMAP, PALETTE, MOTION, SKELETON, CENV }) {
        head[s].assign(c.entry(s, 0), c.entry(s, c.num[s]));
    }
    // Only the item hooks stay of the character's meshes; the others turn into plain joints without a shape.
    std::vector<uint32_t> hooks;
    for (uint32_t i = 0; i < c.num[OBJECT]; i++) {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * i];
        if (rd32(o + O_TYPE) != 2) continue;
        std::string n = c.name(i);
        for (char &ch : n) ch = (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
        if (n.compare(0, 8, "itemhook") == 0) hooks.push_back(i);
        else wr32(o + O_TYPE, 0);
    }
    for (int s : { COLOR, ST, BITMAP, PALETTE, MOTION }) {
        if (c.num[s]) data[s].assign(c.data(s), c.b + c.end[s]);
    }
    for (int s : { BITMAP, PALETTE }) while (data[s].size() % 32) data[s].push_back(0);
    while (data[ST].size() % 4) data[ST].push_back(0);

    // Materials, their textures and the pictures
    uint32_t matBase = c.num[MATERIAL], attrBase = c.num[ATTRIBUTE], bmpBase = c.num[BITMAP], palBase = c.num[PALETTE];
    for (uint32_t i = 0; i < g.num[MATERIAL]; i++) {
        size_t at = head[MATERIAL].size();
        head[MATERIAL].insert(head[MATERIAL].end(), g.entry(MATERIAL, i), g.entry(MATERIAL, i + 1));
        uint8_t *m = &head[MATERIAL][at];
        wr32(m, string(name + "_mat"));
        uint32_t n = rd32(m + 52), a = rd32(m + 56);
        for (uint32_t j = 0; j < n && a + j < g.num[SYMBOL]; j++) wr32(&symbols[4 * (symbolBase + a + j)], g.symbol(a + j) + attrBase);
        wr32(m + 56, symbolBase + a);
    }
    for (uint32_t i = 0; i < g.num[ATTRIBUTE]; i++) {
        size_t at = head[ATTRIBUTE].size();
        head[ATTRIBUTE].insert(head[ATTRIBUTE].end(), g.entry(ATTRIBUTE, i), g.entry(ATTRIBUTE, i + 1));
        uint8_t *a = &head[ATTRIBUTE][at];
        wr32(a, 0xffffffff);
        if (rd32(a + 0x80) != 0xffffffff) wr32(a + 0x80, rd32(a + 0x80) + bmpBase);
    }
    for (int s : { BITMAP, PALETTE }) {
        uint32_t shift = (uint32_t)data[s].size();
        for (uint32_t i = 0; i < g.num[s]; i++) {
            size_t at = head[s].size();
            head[s].insert(head[s].end(), g.entry(s, i), g.entry(s, i + 1));
            uint8_t *e = &head[s][at];
            wr32(e, string(name + "_" + g.text(rd32(e))));
            uint8_t *d = e + (s == BITMAP ? 28 : 12);
            wr32(d, rd32(d) + shift);
            if (s == BITMAP && rd32(e + 20) != 0xffffffff) wr32(e + 20, rd32(e + 20) + palBase);
        }
        if (g.num[s]) data[s].insert(data[s].end(), g.data(s), g.b + g.end[s]);
    }

    // Vertices and normals: the hooks' and the genie's. Every mesh has them twice: the pose, and what is drawn.
    Bytes pose;
    struct Top { size_t object; uint32_t v, n; };
    std::vector<Top> tops;
    Bytes strip, cenvArrays, cenvWeights;
    head[VERTEX].clear(); head[NORMAL].clear(); head[FACE].clear(); head[CENV].clear();
    uint32_t count = 0;
    struct CenvHead { uint32_t name, single, dual, multi, ns, nd, nm, count, copy; };
    std::vector<CenvHead> cenvs;
    auto buffer = [&](int s, uint32_t name, uint32_t count, const Bytes &d) {
        put32(head[s], name);
        put32(head[s], count);
        put32(head[s], (uint32_t)data[s].size());
        put(data[s], d);
        return (uint32_t)(head[s].size() / 12 - 1);
    };
    // Weights are counted from the end of all lists of ties, so those come first, and the weights are put behind.
    const uint8_t *cBase = c.data(CENV);
    size_t cWeights = 0;
    for (uint32_t i = 0; i < c.num[CENV]; i++) {
        const uint8_t *e = c.entry(CENV, i);
        cWeights += 12 * (size_t)rd32(e + 16) + 16 * (size_t)rd32(e + 20) + 16 * (size_t)rd32(e + 24);
    }
    for (uint32_t i : hooks) {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * i];
        const uint8_t *vh = c.entry(VERTEX, rd32(o + O_VERTEX)), *nh = c.entry(NORMAL, rd32(o + O_NORMAL)), *fh = c.entry(FACE, rd32(o + O_FACE));
        uint32_t vn = rd32(vh + 4), nn = rd32(nh + 4), fn = rd32(fh + 4);
        const uint8_t *fd = c.data(FACE) + rd32(fh + 8);
        Bytes v, n, f(fd, fd + 48 * (size_t)fn);
        for (uint32_t j = 0; j < fn; j++) {
            if ((rd16(&f[48 * j]) & 7) == 4) return false;
        }
        const uint8_t *vt = c.b + rd32(o + O_VTXTOP), *nt = c.b + rd32(o + O_NORMTOP);
        if (vt + 12 * (size_t)vn > c.b + c.size || nt + 12 * (size_t)nn > c.b + c.size) return false;
        v.assign(vt, vt + 12 * (size_t)vn);
        n.assign(nt, nt + 12 * (size_t)nn);
        tops.push_back({ i, (uint32_t)pose.size(), 0 });
        put(pose, v);
        tops.back().n = (uint32_t)pose.size();
        put(pose, n);
        wr32(o + O_VERTEX, buffer(VERTEX, rd32(vh), vn, v));
        wr32(o + O_NORMAL, buffer(NORMAL, rd32(nh), nn, n));
        wr32(o + O_FACE, buffer(FACE, rd32(fh), fn, f));
        count++;
        if (rd32(o + O_CENVNUM) != 1) return false;
        const uint8_t *e = c.entry(CENV, rd32(o + O_CENV));
        CenvHead h = { rd32(e), (uint32_t)cenvArrays.size(), 0, 0, rd32(e + 16), rd32(e + 20), rd32(e + 24), rd32(e + 28), rd32(e + 32) };
        cenvArrays.insert(cenvArrays.end(), cBase + rd32(e + 4), cBase + rd32(e + 4) + 12 * (size_t)h.ns);
        h.dual = (uint32_t)cenvArrays.size();
        for (uint32_t j = 0; j < h.nd; j++) {
            const uint8_t *d = cBase + rd32(e + 8) + 16 * j;
            put32(cenvArrays, rd32(d)); put32(cenvArrays, rd32(d + 4)); put32(cenvArrays, rd32(d + 8)); put32(cenvArrays, (uint32_t)cenvWeights.size());
            const uint8_t *w = cBase + cWeights + rd32(d + 12);
            cenvWeights.insert(cenvWeights.end(), w, w + 12 * (size_t)rd32(d + 8));
        }
        h.multi = (uint32_t)cenvArrays.size();
        for (uint32_t j = 0; j < h.nm; j++) {
            const uint8_t *d = cBase + rd32(e + 12) + 16 * j;
            cenvArrays.insert(cenvArrays.end(), d, d + 12);
            put32(cenvArrays, (uint32_t)cenvWeights.size());
            const uint8_t *w = cBase + cWeights + rd32(d + 12);
            cenvWeights.insert(cenvWeights.end(), w, w + 8 * (size_t)rd32(d));
        }
        wr32(o + O_CENV, (uint32_t)cenvs.size());
        cenvs.push_back(h);
    }

    uint32_t objects = c.num[OBJECT];
    for (Mesh &m : meshes) {
        uint32_t name = string(m.name);
        Bytes v, n, st, f;
        Vec3 lo = { 1e9, 1e9, 1e9 }, hi = { -1e9, -1e9, -1e9 };
        for (const Point &p : m.points) {
            putf(v, (float)p.p.x); putf(v, (float)p.p.y); putf(v, (float)p.p.z);
            putf(n, (float)p.n.x); putf(n, (float)p.n.y); putf(n, (float)p.n.z);
            lo = { std::min(lo.x, p.p.x), std::min(lo.y, p.p.y), std::min(lo.z, p.p.z) };
            hi = { std::max(hi.x, p.p.x), std::max(hi.y, p.p.y), std::max(hi.z, p.p.z) };
        }
        for (const auto &s : m.st) { putf(st, s[0]); putf(st, s[1]); }
        for (const Face &q : m.faces) {
            size_t at = f.size();
            f.resize(at + 48);
            wr16(&f[at], (uint32_t)q.count - 1);
            wr16(&f[at + 2], (uint32_t)(q.mat & 0xf000) | ((uint32_t)(q.mat & 0xfff) + matBase));
            for (int j = 0; j < q.count; j++) {
                uint8_t *p = &f[at + 4 + 8 * j];
                wr16(p, (uint32_t)q.c[j].point); wr16(p + 2, (uint32_t)q.c[j].point); wr16(p + 4, 0xffff); wr16(p + 6, (uint32_t)std::max(q.c[j].st, 0));
            }
        }
        size_t at = head[OBJECT].size();
        head[OBJECT].resize(at + kEntry[OBJECT]);
        uint8_t *o = &head[OBJECT][at];
        wr32(o + O_NAME, name);
        wr32(o + O_TYPE, 2);
        wr32(o + O_PARENT, (uint32_t)root);
        for (int t : { O_BASE, O_CURR }) {
            for (int j = 6; j < 9; j++) wrf(o + t + 4 * j, 1);
        }
        wrf(o + O_MIN, (float)lo.x); wrf(o + O_MIN + 4, (float)lo.y); wrf(o + O_MIN + 8, (float)lo.z);
        wrf(o + O_MAX, (float)hi.x); wrf(o + O_MAX + 4, (float)hi.y); wrf(o + O_MAX + 8, (float)hi.z);
        tops.push_back({ objects, (uint32_t)pose.size(), 0 });
        put(pose, v);
        tops.back().n = (uint32_t)pose.size();
        put(pose, n);
        uint32_t vi = buffer(VERTEX, name, (uint32_t)m.points.size(), v), ni = buffer(NORMAL, name, (uint32_t)m.points.size(), n);
        uint32_t fi = buffer(FACE, name, (uint32_t)m.faces.size(), f), si = 0xffffffff;
        if (!m.st.empty()) si = buffer(ST, name, (uint32_t)m.st.size(), st);
        wr32(o + O_FACE, fi); wr32(o + O_VERTEX, vi); wr32(o + O_NORMAL, ni); wr32(o + O_COLOR, 0xffffffff); wr32(o + O_ST, si);
        o[O_WRITE + 1] = 0x96;
        o[O_WRITE + 3] = m.write;
        wr32(o + O_CENVNUM, 1);
        wr32(o + O_CENV, (uint32_t)cenvs.size());
        CenvHead h = { name, (uint32_t)cenvArrays.size(), 0, 0, 0, 0, 0, (uint32_t)m.points.size(), 0 };
        size_t i = 0, total = m.points.size();
        while (i < total && m.points[i].t.a == m.points[i].t.b) {
            size_t j = i;
            while (j < total && m.points[j].t.a == m.points[i].t.a && m.points[j].t.b == m.points[i].t.a) j++;
            put32(cenvArrays, (uint32_t)m.points[i].t.a);
            put16(cenvArrays, (uint32_t)i); put16(cenvArrays, (uint32_t)(j - i)); put16(cenvArrays, (uint32_t)i); put16(cenvArrays, (uint32_t)(j - i));
            h.ns++;
            i = j;
        }
        h.dual = (uint32_t)cenvArrays.size();
        while (i < total) {
            const Tie t = m.points[i].t;
            uint32_t first = (uint32_t)cenvWeights.size(), count = 0;
            while (i < total && m.points[i].t.a == t.a && m.points[i].t.b == t.b) {
                size_t j = i;
                while (j < total && m.points[j].t.a == t.a && m.points[j].t.b == t.b && m.points[j].t.w == m.points[i].t.w) j++;
                putf(cenvWeights, (float)m.points[i].t.w / 16);
                put16(cenvWeights, (uint32_t)i); put16(cenvWeights, (uint32_t)(j - i)); put16(cenvWeights, (uint32_t)i); put16(cenvWeights, (uint32_t)(j - i));
                count++;
                i = j;
            }
            put32(cenvArrays, (uint32_t)t.a); put32(cenvArrays, (uint32_t)t.b); put32(cenvArrays, count); put32(cenvArrays, first);
            h.nd++;
        }
        h.multi = (uint32_t)cenvArrays.size();
        cenvs.push_back(h);
        objects++;
        count++;
    }
    for (const CenvHead &h : cenvs) {
        for (uint32_t v : { h.name, h.single, h.dual, h.multi, h.ns, h.nd, h.nm, h.count, h.copy }) put32(head[CENV], v);
    }
    data[CENV] = cat(cenvArrays, cenvWeights);

    // The new meshes hang on the root
    {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * (size_t)root];
        uint32_t n = rd32(o + O_NCHILD), at = rd32(o + O_CHILD), first = (uint32_t)(symbols.size() / 4);
        for (uint32_t i = 0; i < n; i++) put32(symbols, rd32(&symbols[4 * (at + i)]));
        for (uint32_t i = c.num[OBJECT]; i < objects; i++) put32(symbols, i);
        wr32(o + O_NCHILD, n + objects - c.num[OBJECT]);
        wr32(o + O_CHILD, first);
        if (size != 0) {
            // And the root hangs on one more joint, which no animation knows. It makes everything larger, with the feet still on the ground.
            wr32(o + O_PARENT, objects);
            const size_t top = head[OBJECT].size();
            head[OBJECT].resize(top + kEntry[OBJECT]);
            o = &head[OBJECT][top];
            wr32(o + O_NAME, string(name + "_size"));
            wr32(o + O_PARENT, 0xffffffff);
            wr32(o + O_NCHILD, 1);
            wr32(o + O_CHILD, (uint32_t)(symbols.size() / 4));
            put32(symbols, (uint32_t)root);
            for (int t : { O_BASE, O_CURR }) {
                for (int j = 6; j < 9; j++) wrf(o + t + 4 * j, size);
            }
            objects++;
        }
    }
    for (int s : { MATRIX }) {
        put32(head[s], count);
        put32(head[s], objects);
        put32(head[s], 0);
        data[s].assign(48 * (size_t)(count + objects + count * objects), 0);
    }
    head[SYMBOL] = symbols;
    head[STRING] = strings;

    // Together. The poses are in front of the sections, since they are found by their place in the file.
    out.assign(176, 0);
    memcpy(out.data(), c.b, 8);
    for (const Top &t : tops) {
        uint8_t *o = &head[OBJECT][kEntry[OBJECT] * t.object];
        wr32(o + O_VTXTOP, 176 + t.v);
        wr32(o + O_NORMTOP, 176 + t.n);
    }
    put(out, pose);
    for (int s = 0; s < SECTIONS; s++) {
        while (out.size() % 32) out.push_back(0);
        uint32_t count = kEntry[s] ? (uint32_t)(head[s].size() / kEntry[s]) : 0;
        wr32(&out[8 + 8 * s], (uint32_t)out.size());
        wr32(&out[12 + 8 * s], count);
        put(out, head[s]);
        put(out, data[s]);
    }
    return true;
}

} // namespace partyboard::hsf
