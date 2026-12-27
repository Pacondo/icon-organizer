// Packs groups of icons into tidy rows of boxes inside one area. No Windows code here.
#pragma once
#include <vector>
#include <algorithm>
#include <climits>

struct Box { int x = 0, y = 0, w = 0, h = 0; };
struct Cell { int x = 0, y = 0; };

struct Metrics {
    int cellW, cellH;   // one icon plus its label
    int pad;            // left/right space inside a box
    int gap;            // space between boxes
    int header;         // title strip on top of a box
    int trim;           // unused space under the last label
};

struct Placed { Box box; int cols = 1; std::vector<Cell> cells; };

struct Packing {
    bool fits = false;
    int usedW = 0, usedH = 0;
    std::vector<Placed> groups;     // same order as the counts passed in
    std::vector<std::vector<int>> shelves;  // which groups share a row
};

inline int ceilDiv(int a, int b) { return (a + b - 1) / b; }

// keep = rows from last time, so boxes stay where they are when an icon changes group (may be empty)
// minW = narrowest allowed box per group, so its title is not cut off (may be empty)
inline Packing packGroups(const std::vector<int>& counts, Box area, const Metrics& m, const std::vector<int>& minW = {},
                          const std::vector<std::vector<int>>& keep = {}) {
    Packing out;
    const int n = (int)counts.size();
    out.groups.resize(n);
    if (n == 0) { out.fits = true; return out; }
    int most = *std::max_element(counts.begin(), counts.end());

    auto boxW = [&](int g, int cols) { return std::max(cols * m.cellW + 2 * m.pad, minW.empty() ? 0 : minW[g]); };

    // Best (fewest rows) way to put a set of groups side by side. 0 rows = does not fit.
    auto shelf = [&](const std::vector<int>& set, int& width, int& empty) {
        for (int r = 1; r <= most; r++) {
            int w = m.gap * ((int)set.size() - 1), e = 0;
            for (int g : set) {
                int c = ceilDiv(counts[g], r);
                w += boxW(g, c);
                e += c * r - counts[g];
                int rows = ceilDiv(counts[g], c);
                if (rows > 2 * c) e += (rows - 2 * c) * 300;    // tall thin boxes look odd, so make them cost more
            }
            if (w <= area.w) { width = w; empty = e + r * ((area.w - w) / m.cellW); return r; }
        }
        return 0;
    };
    auto shelfHeight = [&](int r) { return m.header + r * m.cellH - m.trim; };

    std::vector<std::vector<int>> shelves = keep;
    if (!keep.empty()) {
        for (auto& s : keep) { int w = 0, e = 0; if (!shelf(s, w, e)) return out; }
    } else if (n <= 12) {
        const int full = (1 << n) - 1;
        std::vector<long long> cost(full + 1, LLONG_MAX);
        std::vector<long long> price(full + 1, LLONG_MAX);
        std::vector<int> pick(full + 1, 0);
        std::vector<int> set;
        for (int s = 1; s <= full; s++) {
            set.clear();
            for (int g = 0; g < n; g++) if (s >> g & 1) set.push_back(g);
            int w = 0, e = 0, r = shelf(set, w, e);
            int apart = set.back() - set.front() - ((int)set.size() - 1);  // on a tie, keep neighbours together
            if (r) price[s] = (long long)(shelfHeight(r) + m.gap) * 1000 + e * 40 + apart;
        }
        cost[0] = 0;                                    // cost[mask] = best for the groups in mask
        for (int mask = 1; mask <= full; mask++) {
            int low = mask & -mask;
            for (int s = mask; s; s = (s - 1) & mask) {
                if (!(s & low) || price[s] == LLONG_MAX || cost[mask ^ s] == LLONG_MAX) continue;
                long long c = price[s] + cost[mask ^ s];
                if (c < cost[mask]) { cost[mask] = c; pick[mask] = s; }
            }
        }
        if (cost[full] == LLONG_MAX) return out;
        for (int mask = full; mask; mask ^= pick[mask]) {
            set.clear();
            for (int g = 0; g < n; g++) if (pick[mask] >> g & 1) set.push_back(g);
            shelves.push_back(set);
        }
    } else {                                            // many groups: keep adding while the row stays as low
        std::vector<int> cur;
        for (int g = 0; g < n; g++) {
            int w, e, before = cur.empty() ? 0 : shelf(cur, w, e);
            std::vector<int> t = cur; t.push_back(g);
            int alone = shelf({ g }, w, e), both = shelf(t, w, e);
            if (!alone) return out;
            if (!cur.empty() && (!both || both > std::max(before, alone))) { shelves.push_back(cur); cur = { g }; }
            else cur = t;
        }
        shelves.push_back(cur);
    }

    int widest = 0;
    for (auto& s : shelves) { int w = 0, e = 0; shelf(s, w, e); widest = std::max(widest, w); }

    int y = area.y;
    for (auto& s : shelves) {
        int w = 0, e = 0, r = shelf(s, w, e), h = shelfHeight(r);
        int extra = widest - w, x = area.x, k = (int)s.size();
        for (int i = 0; i < k; i++) {
            Placed& p = out.groups[s[i]];
            p.cols = ceilDiv(counts[s[i]], r);
            int grow = extra * (i + 1) / k - extra * i / k;
            p.box = { x, y, boxW(s[i], p.cols) + grow, h };
            int spare = p.box.w - 2 * m.pad - p.cols * m.cellW;
            int inset = spare < m.cellW ? spare / 2 : 0;  // centre small leftovers, else keep left
            for (int j = 0; j < counts[s[i]]; j++)
                p.cells.push_back({ x + m.pad + inset + (j % p.cols) * m.cellW, y + m.header + (j / p.cols) * m.cellH });
            x += p.box.w + m.gap;
        }
        y += h + m.gap;
    }
    out.shelves = shelves;
    out.usedW = widest;
    out.usedH = y - m.gap - area.y;
    out.fits = out.usedH <= area.h;
    return out;
}
