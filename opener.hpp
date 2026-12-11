#pragma once
#include "config.hpp"
#include "kicktable.hpp"
#include "board.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

struct Cell {
    int x = 0;
    int y = 0;
    bool operator==(const Cell& o) const { return x == o.x && y == o.y; }
    bool operator<(const Cell& o) const { return y != o.y ? y < o.y : x < o.x; }
};

struct OpenerStep {
    int type = 0;                // 0..6
    int rot = 0;                 // 0..3
    int x = 0;                   // 4x4 origin X
    int y = 0;                   // 4x4 origin Y
    std::array<Cell, 4> cells{}; // отсортированные 4 клетки на поле
    int phase = 0;               // номер фазы (растёт после очистки линий)
};

struct Opener {
    std::string name;
    std::string filePath;
    bool enabled = true;
    std::vector<OpenerStep> steps;
    std::vector<std::vector<int>> validQueues;
    int validCount = 0;
    int totalTested = 0;
    float validBagPercent = 0.f;
};

enum class TrainMode {
    EasyHints = 0,   // Серые подсказки
    MediumUndo = 1,  // Без подсказок, откат хода при ошибке
    HardRestart = 2, // Без подсказок, перезапуск при ошибке
    FreeSandbox = 3  // Свободная практика 0G
};

namespace OpenerSolver {

    inline int charToPiece(char ch) {
        switch (std::toupper(static_cast<unsigned char>(ch))) {
        case 'I': return PIECE_I;
        case 'O': return PIECE_O;
        case 'T': return PIECE_T;
        case 'S': return PIECE_S;
        case 'Z': return PIECE_Z;
        case 'J': return PIECE_J;
        case 'L': return PIECE_L;
        default:  return -1;
        }
    }

    inline char pieceToChar(int type) {
        static constexpr const char* LETTERS = "IOTSZJL";
        if (type >= 0 && type < 7) return LETTERS[type];
        return '?';
    }

    inline std::string queueToString(const std::vector<int>& q) {
        std::string s;
        s.reserve(q.size());
        for (int t : q) s.push_back(pieceToChar(t));
        return s;
    }

    inline std::vector<int> stringToQueue(const std::string& s) {
        std::vector<int> q;
        for (char ch : s) {
            int p = charToPiece(ch);
            if (p != -1) q.push_back(p);
        }
        return q;
    }

    inline std::array<Cell, 4> getPieceCells(int type, int rot, int px, int py) {
        std::array<Cell, 4> out{};
        int idx = 0;
        const Matrix& mat = PIECES[type][rot];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                if (mat[r][c]) {
                    out[idx++] = { px + c, py + r };
                }
            }
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    inline bool canPlaceGrid(const Grid& grid, int type, int rot, int px, int py) {
        const Matrix& mat = PIECES[type][rot];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                if (mat[r][c] == 0) continue;
                int bx = px + c;
                int by = py + r;
                if (bx < 0 || bx >= BOARD_WIDTH || by < 0 || by >= BOARD_HEIGHT) return false;
                if (grid[by][bx] != 0) return false;
            }
        }
        return true;
    }

    inline bool hasSupport(const Grid& grid, const std::array<Cell, 4>& cells) {
        for (const auto& c : cells) {
            if (c.y == BOARD_HEIGHT - 1 || grid[c.y + 1][c.x] != 0) {
                return true;
            }
        }
        return false;
    }

    inline bool tryRotateGrid(const Grid& grid, int type, int fromRot, int delta, int& x, int& y, int& rotOut) {
        int toRot = (fromRot + delta + 4) % 4;
        bool is180 = (delta == 2 || delta == -2);

        if (type == PIECE_O) {
            if (canPlaceGrid(grid, type, toRot, x, y)) {
                rotOut = toRot;
                return true;
            }
            return false;
        }

        if (is180) {
            if (type == PIECE_L || type == PIECE_J || type == PIECE_T) {
                for (const auto& k : KICKS_LJT_180[fromRot]) {
                    if (canPlaceGrid(grid, type, toRot, x + k.x, y + k.y)) {
                        x += k.x;
                        y += k.y;
                        rotOut = toRot;
                        return true;
                    }
                }
            }
            else {
                for (const auto& k : KICKS_SZI_180[fromRot]) {
                    if (canPlaceGrid(grid, type, toRot, x + k.x, y + k.y)) {
                        x += k.x;
                        y += k.y;
                        rotOut = toRot;
                        return true;
                    }
                }
            }
            return false;
        }

        int idx = getTransition90Index(fromRot, toRot);
        const auto& table = (type == PIECE_I) ? KICKS_I_90[idx] : KICKS_JLSTZ[idx];
        for (const auto& k : table) {
            if (canPlaceGrid(grid, type, toRot, x + k.x, y + k.y)) {
                x += k.x;
                y += k.y;
                rotOut = toRot;
                return true;
            }
        }
        return false;
    }

    // Проверяет: 1) клетки пусты, 2) есть опора снизу (пол или другой блок), 3) фигура достижима со спавна по SRS+
    inline bool isPlacementReachable(const Grid& grid, const OpenerStep& step) {
        for (const auto& c : step.cells) {
            if (c.x < 0 || c.x >= BOARD_WIDTH || c.y < 0 || c.y >= BOARD_HEIGHT) return false;
            if (grid[c.y][c.x] != 0) return false;
        }
        if (!hasSupport(grid, step.cells)) return false;

        const int spawnX = 3;
        const int spawnY = BUFFER_HEIGHT - 2; // 18
        if (!canPlaceGrid(grid, step.type, 0, spawnX, spawnY)) return false;

        // Быстрая проверка прямого сброса сверху без навесов
        if (step.y >= spawnY) {
            int rx = spawnX, ry = spawnY, rr = 0;
            bool rotOk = (step.rot == 0);
            if (!rotOk) {
                if (step.rot == 1) rotOk = tryRotateGrid(grid, step.type, 0, +1, rx, ry, rr);
                else if (step.rot == 3) rotOk = tryRotateGrid(grid, step.type, 0, -1, rx, ry, rr);
                else rotOk = tryRotateGrid(grid, step.type, 0, 2, rx, ry, rr);
            }
            if (rotOk && ry == spawnY) {
                int dir = (step.x >= rx) ? 1 : -1;
                bool slideOk = true;
                for (int cx = rx; cx != step.x; cx += dir) {
                    if (!canPlaceGrid(grid, step.type, rr, cx + dir, ry)) {
                        slideOk = false;
                        break;
                    }
                }
                if (slideOk) {
                    bool dropOk = true;
                    for (int cy = ry; cy <= step.y; ++cy) {
                        if (!canPlaceGrid(grid, step.type, rr, step.x, cy)) {
                            dropOk = false;
                            break;
                        }
                    }
                    if (dropOk) return true;
                }
            }
        }

        // Полный BFS по (x, y, rot) со всеми киками SRS+ и 180°
        struct Node { int x, y, rot; };
        uint8_t visited[BOARD_HEIGHT][16][4]{};
        Node q[BOARD_HEIGHT * 16 * 4];
        int head = 0, tail = 0;

        visited[spawnY][spawnX + 3][0] = 1;
        q[tail++] = { spawnX, spawnY, 0 };

        while (head < tail) {
            Node cur = q[head++];
            if (getPieceCells(step.type, cur.rot, cur.x, cur.y) == step.cells) {
                return true;
            }

            const int dx[3] = { -1, 1, 0 };
            const int dy[3] = { 0, 0, 1 };
            for (int i = 0; i < 3; ++i) {
                int nx = cur.x + dx[i];
                int ny = cur.y + dy[i];
                if (ny >= 0 && ny < BOARD_HEIGHT && nx + 3 >= 0 && nx + 3 < 16) {
                    if (!visited[ny][nx + 3][cur.rot] && canPlaceGrid(grid, step.type, cur.rot, nx, ny)) {
                        visited[ny][nx + 3][cur.rot] = 1;
                        q[tail++] = { nx, ny, cur.rot };
                    }
                }
            }

            const int deltas[3] = { 1, -1, 2 };
            for (int d : deltas) {
                int nx = cur.x, ny = cur.y, nr = cur.rot;
                if (tryRotateGrid(grid, step.type, cur.rot, d, nx, ny, nr)) {
                    if (ny >= 0 && ny < BOARD_HEIGHT && nx + 3 >= 0 && nx + 3 < 16 && !visited[ny][nx + 3][nr]) {
                        visited[ny][nx + 3][nr] = 1;
                        q[tail++] = { nx, ny, nr };
                    }
                }
            }
        }
        return false;
    }

    inline int minPhase(const std::vector<OpenerStep>& remaining) {
        int p = 1000000000;
        for (const auto& s : remaining) p = std::min(p, s.phase);
        return p;
    }

    inline bool tryApplyStep(Grid& grid, std::vector<OpenerStep>& remaining, int matchIdx) {
        const OpenerStep chosen = remaining[matchIdx];
        const int phase = chosen.phase;

        Grid nextGrid = grid;
        for (const auto& c : chosen.cells) {
            if (c.x < 0 || c.x >= BOARD_WIDTH || c.y < 0 || c.y >= BOARD_HEIGHT) return false;
            if (nextGrid[c.y][c.x] != 0) return false;
            nextGrid[c.y][c.x] = chosen.type + 1;
        }

        std::vector<int> fullRows;
        for (int r = 0; r < BOARD_HEIGHT; ++r) {
            bool full = true;
            for (int c = 0; c < BOARD_WIDTH; ++c) {
                if (nextGrid[r][c] == 0) { full = false; break; }
            }
            if (full) fullRows.push_back(r);
        }

        if (!fullRows.empty()) {
            for (int i = 0; i < static_cast<int>(remaining.size()); ++i) {
                if (i == matchIdx || remaining[i].phase != phase) continue;
                int minY = BOARD_HEIGHT, maxY = -1;
                for (const auto& c : remaining[i].cells) {
                    minY = std::min(minY, c.y);
                    maxY = std::max(maxY, c.y);
                    for (int fr : fullRows) {
                        if (c.y == fr) return false;
                    }
                }
                for (int fr : fullRows) {
                    if (minY < fr && maxY > fr) return false;
                }
            }
        }

        std::vector<OpenerStep> nextRem;
        nextRem.reserve(remaining.size() - 1);
        for (int i = 0; i < static_cast<int>(remaining.size()); ++i) {
            if (i != matchIdx) nextRem.push_back(remaining[i]);
        }

        if (!fullRows.empty()) {
            int writeRow = BOARD_HEIGHT - 1;
            for (int r = BOARD_HEIGHT - 1; r >= 0; --r) {
                bool isCleared = false;
                for (int fr : fullRows) {
                    if (fr == r) { isCleared = true; break; }
                }
                if (!isCleared) {
                    if (writeRow != r) nextGrid[writeRow] = nextGrid[r];
                    --writeRow;
                }
            }
            for (int r = writeRow; r >= 0; --r) nextGrid[r].fill(0);

            for (auto& st : nextRem) {
                if (st.phase != phase) continue;
                int shift = 0;
                for (int fr : fullRows) {
                    if (st.cells[0].y < fr) ++shift;
                }
                if (shift > 0) {
                    for (auto& c : st.cells) c.y += shift;
                    st.y += shift;
                }
            }
        }

        grid = nextGrid;
        remaining = std::move(nextRem);
        return true;
    }

    struct MemoKey {
        int qIdx;
        int hold;
        uint64_t mask;
        bool operator==(const MemoKey& o) const {
            return qIdx == o.qIdx && hold == o.hold && mask == o.mask;
        }
    };

    struct MemoHash {
        size_t operator()(const MemoKey& k) const {
            uint64_t h = k.mask * 11400714819323198485ULL;
            h ^= static_cast<uint64_t>(k.qIdx + 1) * 0x9e3779b97f4a7c15ULL;
            h ^= static_cast<uint64_t>(k.hold + 2) * 0xbf58476d1ce4e5b9ULL;
            return static_cast<size_t>(h);
        }
    };

    // Проверяет, можно ли достроить startRemaining с данной доской, строгой очередью queue и hold
    inline bool canBuildFromState(const Grid& startGrid,
        const std::vector<OpenerStep>& startRemaining,
        const std::vector<int>& queue,
        int startHold)
    {
        if (startRemaining.empty()) return true;
        if (startRemaining.size() > 60) return false;

        std::unordered_set<MemoKey, MemoHash> failed;
        int nodes = 0;

        auto tryPlaceAndRecurse = [&](auto& self,
            const Grid& grid,
            const std::vector<OpenerStep>& rem,
            const std::vector<int>& remIds,
            uint64_t mask,
            int qIdx,
            int hold,
            int pieceType,
            int nextQIdx,
            int nextHold) -> bool
            {
                int curPhase = minPhase(rem);
                for (int i = 0; i < static_cast<int>(rem.size()); ++i) {
                    if (rem[i].phase != curPhase || rem[i].type != pieceType) continue;
                    if (!isPlacementReachable(grid, rem[i])) continue;

                    Grid nextGrid = grid;
                    std::vector<OpenerStep> nextRem = rem;
                    if (!tryApplyStep(nextGrid, nextRem, i)) continue;

                    std::vector<int> nextIds;
                    nextIds.reserve(remIds.size() - 1);
                    for (int j = 0; j < static_cast<int>(remIds.size()); ++j) {
                        if (j != i) nextIds.push_back(remIds[j]);
                    }
                    uint64_t nextMask = mask | (1ULL << remIds[i]);
                    if (self(self, nextGrid, nextRem, nextIds, nextMask, nextQIdx, nextHold)) {
                        return true;
                    }
                }
                return false;
            };

        auto dfs = [&](auto& self,
            const Grid& grid,
            const std::vector<OpenerStep>& rem,
            const std::vector<int>& remIds,
            uint64_t mask,
            int qIdx,
            int hold) -> bool
            {
                if (rem.empty()) return true;
                if (++nodes > 25000) return false;

                MemoKey key{ qIdx, hold, mask };
                if (failed.find(key) != failed.end()) return false;

                // Вариант 1: поставить текущую фигуру queue[qIdx]
                if (qIdx < static_cast<int>(queue.size())) {
                    if (tryPlaceAndRecurse(self, grid, rem, remIds, mask, qIdx, hold, queue[qIdx], qIdx + 1, hold)) {
                        return true;
                    }
                }

                // Вариант 2: использовать Hold
                if (hold == -1) {
                    if (qIdx + 1 < static_cast<int>(queue.size())) {
                        if (tryPlaceAndRecurse(self, grid, rem, remIds, mask, qIdx, hold, queue[qIdx + 1], qIdx + 2, queue[qIdx])) {
                            return true;
                        }
                    }
                }
                else {
                    if (qIdx < static_cast<int>(queue.size())) {
                        if (tryPlaceAndRecurse(self, grid, rem, remIds, mask, qIdx, hold, hold, qIdx + 1, queue[qIdx])) {
                            return true;
                        }
                    }
                    else {
                        // Конец очереди текущего бэга: ставим оставшуюся фигуру из Hold
                        if (tryPlaceAndRecurse(self, grid, rem, remIds, mask, qIdx, hold, hold, qIdx, -1)) {
                            return true;
                        }
                    }
                }

                failed.insert(key);
                return false;
            };

        std::vector<int> ids(startRemaining.size());
        for (int i = 0; i < static_cast<int>(ids.size()); ++i) ids[i] = i;

        return dfs(dfs, startGrid, startRemaining, ids, 0ULL, 0, startHold);
    }

    inline bool canBuild(const Opener& opener, const std::vector<int>& queue) {
        Grid emptyGrid{};
        return canBuildFromState(emptyGrid, opener.steps, queue, -1);
    }

    inline std::vector<int> makeBagQueue(int minPieces, std::mt19937& rng) {
        int bags = std::max(1, (minPieces + 6) / 7);
        std::vector<int> q;
        q.reserve(bags * 7);
        for (int b = 0; b < bags; ++b) {
            std::array<int, 7> bag = { 0, 1, 2, 3, 4, 5, 6 };
            std::shuffle(bag.begin(), bag.end(), rng);
            q.insert(q.end(), bag.begin(), bag.end());
        }
        return q;
    }

    inline bool isSingleBagNoDuplicates(const Opener& op) {
        if (op.steps.empty() || op.steps.size() > 7) return false;
        std::array<bool, 7> seen{};
        for (const auto& s : op.steps) {
            if (s.type < 0 || s.type >= 7 || seen[s.type]) return false;
            seen[s.type] = true;
        }
        return true;
    }

    // Вычисляет все возможные очереди и точный шанс выпадения
    inline void computeValidQueues(Opener& op, std::mt19937& rng) {
        op.validQueues.clear();
        op.validCount = 0;
        op.totalTested = 0;
        op.validBagPercent = 0.f;

        if (op.steps.empty()) return;

        // 1-бэговый опенер (<= 7 фигур без дублей): полный перебор всех 7! = 5040 перестановок!
        if (isSingleBagNoDuplicates(op)) {
            const int n = static_cast<int>(op.steps.size());
            bool hasLineClears = false;
            for (const auto& st : op.steps) {
                if (st.phase > 0) { hasLineClears = true; break; }
            }

            std::array<int, 7> perm = { 0, 1, 2, 3, 4, 5, 6 };

            if (!hasLineClears) {
                // Предварительный расчёт достижимых позиций (учитывая опору на землю и блоки) для всех 2^n состояний
                const int numMasks = 1 << n;
                std::vector<uint8_t> placeable(numMasks, 0);
                for (int mask = 0; mask < numMasks; ++mask) {
                    Grid g{};
                    for (int i = 0; i < n; ++i) {
                        if (mask & (1 << i)) {
                            for (const auto& c : op.steps[i].cells) {
                                g[c.y][c.x] = op.steps[i].type + 1;
                            }
                        }
                    }
                    uint8_t avail = 0;
                    for (int i = 0; i < n; ++i) {
                        if (mask & (1 << i)) continue;
                        if (isPlacementReachable(g, op.steps[i])) {
                            avail |= static_cast<uint8_t>(1 << i);
                        }
                    }
                    placeable[mask] = avail;
                }

                std::array<int, 7> typeToStep;
                typeToStep.fill(-1);
                for (int i = 0; i < n; ++i) {
                    typeToStep[op.steps[i].type] = i;
                }

                const int fullMask = numMasks - 1;
                do {
                    uint8_t failed[8][8][128]{};
                    auto dfsFast = [&](auto& self, int qIdx, int hold, int mask) -> bool {
                        if (mask == fullMask) return true;
                        if (failed[qIdx][hold + 1][mask]) return false;

                        uint8_t avail = placeable[mask];

                        if (qIdx < 7) {
                            int idx = typeToStep[perm[qIdx]];
                            if (idx != -1 && (avail & (1 << idx))) {
                                if (self(self, qIdx + 1, hold, mask | (1 << idx))) return true;
                            }
                        }

                        if (hold == -1) {
                            if (qIdx + 1 < 7) {
                                int idx = typeToStep[perm[qIdx + 1]];
                                if (idx != -1 && (avail & (1 << idx))) {
                                    if (self(self, qIdx + 2, perm[qIdx], mask | (1 << idx))) return true;
                                }
                            }
                        }
                        else {
                            int idx = typeToStep[hold];
                            if (idx != -1 && (avail & (1 << idx))) {
                                if (qIdx < 7) {
                                    if (self(self, qIdx + 1, perm[qIdx], mask | (1 << idx))) return true;
                                }
                                else {
                                    if (self(self, qIdx, -1, mask | (1 << idx))) return true;
                                }
                            }
                        }

                        failed[qIdx][hold + 1][mask] = 1;
                        return false;
                        };

                    if (dfsFast(dfsFast, 0, -1, 0)) {
                        op.validQueues.emplace_back(perm.begin(), perm.end());
                    }
                } while (std::next_permutation(perm.begin(), perm.end()));
            }
            else {
                // С очисткой линий внутри 1-го бэга: полный перебор 5040 через canBuild
                do {
                    std::vector<int> qVec(perm.begin(), perm.end());
                    if (canBuild(op, qVec)) {
                        op.validQueues.push_back(std::move(qVec));
                    }
                } while (std::next_permutation(perm.begin(), perm.end()));
            }

            op.totalTested = 5040;
            op.validCount = static_cast<int>(op.validQueues.size());
            op.validBagPercent = 100.f * static_cast<float>(op.validCount) / 5040.f;
            return;
        }

        // Многобэговый опенер (> 7 фигур): проверяем 2000 случайных мульти-бэг очередей
        const int n = static_cast<int>(op.steps.size());
        const int bagPieces = ((n + 6) / 7) * 7;
        const int samples = 2000;
        std::unordered_set<std::string> seen;

        for (int i = 0; i < samples; ++i) {
            auto q = makeBagQueue(bagPieces, rng);
            if (canBuild(op, q)) {
                ++op.validCount;
                std::string key = queueToString(q);
                if (seen.insert(key).second) {
                    op.validQueues.push_back(std::move(q));
                }
            }
        }
        op.totalTested = samples;
        op.validBagPercent = 100.f * static_cast<float>(op.validCount) / static_cast<float>(samples);
    }

    // Подбирает случайную очередь из сохранённых допустимых очередей target,
    // стараясь выбрать такую, при которой нельзя построить остальные выбранные опенеры.
    inline std::vector<int> generateTrainingQueue(const Opener& target,
        const std::vector<const Opener*>& allActive,
        std::mt19937& rng,
        bool& outExclusive,
        bool& outValidFound)
    {
        outExclusive = false;
        outValidFound = false;

        if (target.validQueues.empty()) {
            std::vector<int> forced;
            for (const auto& s : target.steps) forced.push_back(s.type);
            return forced;
        }

        outValidFound = true;

        if (allActive.size() <= 1) {
            std::uniform_int_distribution<size_t> dist(0, target.validQueues.size() - 1);
            return target.validQueues[dist(rng)];
        }

        // Проверяем, все ли активные опенеры 1-бэговые (с точными списками)
        bool allSingleBag = (target.steps.size() <= 7);
        std::unordered_set<std::string> forbidden7;
        std::vector<const Opener*> multiBagOthers;

        for (const Opener* op : allActive) {
            if (op == &target) continue;
            if (op->steps.size() <= 7 && !op->validQueues.empty()) {
                for (const auto& vq : op->validQueues) {
                    forbidden7.insert(queueToString(vq));
                }
            }
            else {
                allSingleBag = false;
                multiBagOthers.push_back(op);
            }
        }

        // Если все опенеры 1-бэговые, точный поиск разности множеств за миллисекунду
        if (allSingleBag && multiBagOthers.empty()) {
            std::vector<const std::vector<int>*> exclusiveList;
            for (const auto& q : target.validQueues) {
                if (forbidden7.find(queueToString(q)) == forbidden7.end()) {
                    exclusiveList.push_back(&q);
                }
            }
            if (!exclusiveList.empty()) {
                outExclusive = true;
                std::uniform_int_distribution<size_t> dist(0, exclusiveList.size() - 1);
                return *exclusiveList[dist(rng)];
            }
            std::uniform_int_distribution<size_t> dist(0, target.validQueues.size() - 1);
            return target.validQueues[dist(rng)];
        }

        // Смешанный или многобэговый случай: случайный перебор среди validQueues
        std::vector<size_t> indices(target.validQueues.size());
        for (size_t i = 0; i < indices.size(); ++i) indices[i] = i;
        std::shuffle(indices.begin(), indices.end(), rng);

        int maxOtherLen = static_cast<int>(target.steps.size());
        for (const Opener* op : allActive) {
            maxOtherLen = std::max(maxOtherLen, static_cast<int>(op->steps.size()));
        }
        int needLen = ((maxOtherLen + 6) / 7) * 7;

        size_t limit = std::min<size_t>(indices.size(), 600);
        for (size_t k = 0; k < limit; ++k) {
            const auto& baseQ = target.validQueues[indices[k]];

            if (baseQ.size() == 7 && forbidden7.find(queueToString(baseQ)) != forbidden7.end()) {
                continue;
            }

            std::vector<int> testQ = baseQ;
            if (static_cast<int>(testQ.size()) < needLen) {
                auto tail = makeBagQueue(needLen - static_cast<int>(testQ.size()), rng);
                testQ.insert(testQ.end(), tail.begin(), tail.end());
            }

            bool otherWorks = false;
            if (baseQ.size() > 7) {
                std::vector<int> prefix7(baseQ.begin(), baseQ.begin() + 7);
                if (forbidden7.find(queueToString(prefix7)) != forbidden7.end()) {
                    otherWorks = true;
                }
            }
            if (!otherWorks) {
                for (const Opener* op : multiBagOthers) {
                    if (canBuild(*op, testQ)) {
                        otherWorks = true;
                        break;
                    }
                }
            }
            if (!otherWorks) {
                outExclusive = true;
                return baseQ;
            }
        }

        std::uniform_int_distribution<size_t> dist(0, target.validQueues.size() - 1);
        return target.validQueues[dist(rng)];
    }

} // namespace OpenerSolver

namespace OpenerStorage {

    namespace fs = std::filesystem;

    inline std::string makeSafeFileName(const std::string& name) {
        std::string safe;
        for (char ch : name) {
            unsigned char u = static_cast<unsigned char>(ch);
            if (std::isalnum(u) || ch == '-' || ch == '_') {
                safe.push_back(ch);
            }
            else if (ch == ' ') {
                safe.push_back('_');
            }
        }
        if (safe.empty()) safe = "opener";
        return safe;
    }

    inline std::string trim(const std::string& s) {
        size_t a = 0;
        while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
        size_t b = s.size();
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
        return s.substr(a, b - a);
    }

    inline void saveOne(Opener& op) {
        fs::create_directories("openers");

        if (op.filePath.empty()) {
            std::string base = makeSafeFileName(op.name);
            std::string candidate = "openers/" + base + ".txt";
            int suffix = 2;
            while (fs::exists(candidate)) {
                candidate = "openers/" + base + "_" + std::to_string(suffix++) + ".txt";
            }
            op.filePath = candidate;
        }

        std::ofstream out(op.filePath);
        if (!out) return;

        out << "# Opener Helper - Opener File (human-readable & editable)\n";
        out << "# Pieces: I O T S Z J L\n";
        out << "# Step format: <Piece> <Rot 0..3> <X> <Y> <Phase> | <x0>,<y0> <x1>,<y1> <x2>,<y2> <x3>,<y3>\n";
        out << "# Note: If you delete QUEUES section and restart, queues will be recalculated.\n\n";

        out << "NAME: " << op.name << "\n";
        out << "ENABLED: " << (op.enabled ? 1 : 0) << "\n";
        out << "VALID_BAGS: " << op.validCount << " / " << op.totalTested
            << " (" << std::fixed << std::setprecision(2) << op.validBagPercent << "%)\n\n";

        out << "STEPS: " << op.steps.size() << "\n";
        for (const auto& st : op.steps) {
            out << OpenerSolver::pieceToChar(st.type) << " "
                << st.rot << " " << st.x << " " << st.y << " " << st.phase << " |";
            for (const auto& c : st.cells) {
                out << " " << c.x << "," << c.y;
            }
            out << "\n";
        }

        // ASCII-превью 1-го бэга (фазы 0) в комментариях
        Grid preview{};
        int minRow = BOARD_HEIGHT;
        for (const auto& st : op.steps) {
            if (st.phase != 0) break;
            for (const auto& c : st.cells) {
                if (c.x >= 0 && c.x < BOARD_WIDTH && c.y >= 0 && c.y < BOARD_HEIGHT) {
                    preview[c.y][c.x] = st.type + 1;
                    minRow = std::min(minRow, c.y);
                }
            }
        }
        if (minRow < BOARD_HEIGHT) {
            out << "\n# Visual preview (Phase 1):\n";
            for (int r = std::max(0, minRow); r < BOARD_HEIGHT; ++r) {
                out << "# ";
                for (int c = 0; c < BOARD_WIDTH; ++c) {
                    out << (preview[r][c] == 0 ? '.' : OpenerSolver::pieceToChar(preview[r][c] - 1));
                    if (c + 1 < BOARD_WIDTH) out << ' ';
                }
                out << "\n";
            }
        }

        out << "\nQUEUES: " << op.validQueues.size() << "\n";
        for (const auto& q : op.validQueues) {
            out << OpenerSolver::queueToString(q) << "\n";
        }
    }

    inline void deleteFile(const Opener& op) {
        if (!op.filePath.empty()) {
            std::error_code ec;
            fs::remove(op.filePath, ec);
        }
    }

    inline std::vector<Opener> createDefaultSamples() {
        std::vector<Opener> list;

        // Sample 1: TKI-Style (7 pcs)
        {
            Opener op;
            op.name = "Sample TKI-Style";
            op.filePath = "openers/Sample_TKI-Style.txt";
            op.enabled = true;
            const int raw[7][4] = {
                { 0, 0, 0, 38 },
                { 5, 0, 0, 36 },
                { 6, 0, 5, 37 },
                { 1, 0, 7, 37 },
                { 3, 0, 5, 36 },
                { 4, 0, 7, 35 },
                { 2, 0, 0, 34 }
            };
            for (const auto& s : raw) {
                op.steps.push_back({ s[0], s[1], s[2], s[3], OpenerSolver::getPieceCells(s[0], s[1], s[2], s[3]), 0 });
            }
            list.push_back(op);
        }

        // Sample 2: MKO-Style (7 pcs)
        {
            Opener op;
            op.name = "Sample MKO-Style";
            op.filePath = "openers/Sample_MKO-Style.txt";
            op.enabled = true;
            const int raw[7][4] = {
                { 1, 0, -1, 37 },
                { 0, 0,  6, 38 },
                { 6, 0,  0, 35 },
                { 5, 0,  6, 36 },
                { 4, 0,  7, 35 },
                { 3, 0,  0, 34 },
                { 2, 0,  3, 37 }
            };
            for (const auto& s : raw) {
                op.steps.push_back({ s[0], s[1], s[2], s[3], OpenerSolver::getPieceCells(s[0], s[1], s[2], s[3]), 0 });
            }
            list.push_back(op);
        }

        return list;
    }

    inline bool loadOne(const std::string& path, Opener& outOp, std::mt19937& rng) {
        std::ifstream in(path);
        if (!in) return false;

        outOp = Opener{};
        outOp.filePath = path;

        std::string line;
        int expectedSteps = -1;
        bool readingSteps = false;
        bool readingQueues = false;
        bool hadQueuesHeader = false;

        while (std::getline(in, line)) {
            line = trim(line);
            if (line.empty() || line[0] == '#') continue;

            if (line.rfind("NAME:", 0) == 0) {
                outOp.name = trim(line.substr(5));
                readingSteps = readingQueues = false;
            }
            else if (line.rfind("ENABLED:", 0) == 0) {
                outOp.enabled = (std::stoi(trim(line.substr(8))) != 0);
                readingSteps = readingQueues = false;
            }
            else if (line.rfind("VALID_BAGS:", 0) == 0) {
                std::string rest = trim(line.substr(11));
                std::istringstream iss(rest);
                char slash = 0;
                int vc = 0, tt = 0;
                if (iss >> vc >> slash >> tt) {
                    outOp.validCount = vc;
                    outOp.totalTested = tt;
                    if (tt > 0) outOp.validBagPercent = 100.f * static_cast<float>(vc) / static_cast<float>(tt);
                }
                readingSteps = readingQueues = false;
            }
            else if (line.rfind("STEPS:", 0) == 0) {
                expectedSteps = std::stoi(trim(line.substr(6)));
                readingSteps = true;
                readingQueues = false;
            }
            else if (line.rfind("QUEUES:", 0) == 0) {
                hadQueuesHeader = true;
                readingSteps = false;
                readingQueues = true;
            }
            else if (readingSteps) {
                // Формат: <Piece> <Rot> <X> <Y> <Phase> | <x0>,<y0> ...
                std::string clean = line;
                for (char& ch : clean) {
                    if (ch == '|' || ch == ',') ch = ' ';
                }
                std::istringstream iss(clean);
                std::string pieceTok;
                OpenerStep st;
                if (iss >> pieceTok >> st.rot >> st.x >> st.y >> st.phase) {
                    if (pieceTok.size() == 1 && OpenerSolver::charToPiece(pieceTok[0]) != -1) {
                        st.type = OpenerSolver::charToPiece(pieceTok[0]);
                    }
                    else {
                        st.type = std::stoi(pieceTok);
                    }
                    bool cellsOk = true;
                    for (int k = 0; k < 4; ++k) {
                        if (!(iss >> st.cells[k].x >> st.cells[k].y)) cellsOk = false;
                    }
                    if (cellsOk && st.type >= 0 && st.type < 7 && st.rot >= 0 && st.rot < 4) {
                        std::sort(st.cells.begin(), st.cells.end());
                        outOp.steps.push_back(st);
                    }
                }
                if (expectedSteps >= 0 && static_cast<int>(outOp.steps.size()) >= expectedSteps) {
                    readingSteps = false;
                }
            }
            else if (readingQueues) {
                auto q = OpenerSolver::stringToQueue(line);
                if (!q.empty()) {
                    outOp.validQueues.push_back(std::move(q));
                }
            }
        }

        if (outOp.steps.empty()) return false;
        if (outOp.name.empty()) outOp.name = fs::path(path).stem().string();

        if (!hadQueuesHeader || outOp.validQueues.empty()) {
            OpenerSolver::computeValidQueues(outOp, rng);
            saveOne(outOp);
        }
        else if (OpenerSolver::isSingleBagNoDuplicates(outOp)) {
            outOp.validCount = static_cast<int>(outOp.validQueues.size());
            outOp.totalTested = 5040;
            outOp.validBagPercent = 100.f * static_cast<float>(outOp.validCount) / 5040.f;
        }

        return true;
    }

    inline std::vector<Opener> loadAll(std::mt19937& rng) {
        fs::create_directories("openers");

        std::vector<std::string> files;
        for (const auto& entry : fs::directory_iterator("openers")) {
            if (entry.is_regular_file() && entry.path().extension() == ".txt") {
                files.push_back(entry.path().string());
            }
        }
        std::sort(files.begin(), files.end());

        std::vector<Opener> list;
        if (files.empty()) {
            list = createDefaultSamples();
            for (auto& op : list) {
                OpenerSolver::computeValidQueues(op, rng);
                saveOne(op);
            }
            return list;
        }

        for (const auto& p : files) {
            Opener op;
            if (loadOne(p, op, rng)) {
                list.push_back(std::move(op));
            }
        }
        return list;
    }

} // namespace OpenerStorage