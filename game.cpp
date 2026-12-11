#include "includes.h"

#include <algorithm>
#include <array>
#include <deque>
#include <iomanip>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

    enum class AppScreen {
        Menu,
        Settings,
        Record,
        Train
    };

    struct FontHolder {
        sf::Font font;
        bool loaded = false;

        void init() {
            const std::array<const char*, 6> paths = {
                "font.ttf",
                "C:/Windows/Fonts/segoeui.ttf",
                "C:/Windows/Fonts/arial.ttf",
                "C:/Windows/Fonts/consola.ttf",
                "C:/Windows/Fonts/tahoma.ttf",
                "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
            };
            for (const char* p : paths) {
                if (font.openFromFile(p)) {
                    loaded = true;
                    return;
                }
            }
        }
    };

    void drawText(sf::RenderWindow& win, const FontHolder& fh, const std::string& str,
        sf::Vector2f pos, unsigned int size, sf::Color color, bool centerX = false, bool centerY = false)
    {
        if (!fh.loaded || str.empty()) return;
        sf::Text t(fh.font, str, size);
        t.setFillColor(color);
        sf::FloatRect b = t.getLocalBounds();
        float ox = centerX ? (b.position.x + b.size.x * 0.5f) : b.position.x;
        float oy = centerY ? (b.position.y + b.size.y * 0.5f) : b.position.y;
        t.setOrigin({ ox, oy });
        t.setPosition(pos);
        win.draw(t);
    }

    bool drawButton(sf::RenderWindow& win, const FontHolder& fh, sf::FloatRect rect,
        const std::string& label, sf::Vector2f mousePos, unsigned int fontSize,
        sf::Color fill = sf::Color(35, 38, 52), sf::Color border = sf::Color(90, 95, 125),
        sf::Color textColor = sf::Color::White, bool disabled = false)
    {
        bool hover = !disabled && rect.contains(mousePos);
        sf::RectangleShape box(rect.size);
        box.setPosition(rect.position);
        if (hover) {
            fill.r = static_cast<uint8_t>(std::min(255, fill.r + 22));
            fill.g = static_cast<uint8_t>(std::min(255, fill.g + 22));
            fill.b = static_cast<uint8_t>(std::min(255, fill.b + 28));
            border = sf::Color(165, 175, 220);
        }
        box.setFillColor(fill);
        box.setOutlineThickness(2.f);
        box.setOutlineColor(border);
        win.draw(box);

        drawText(win, fh, label,
            { rect.position.x + rect.size.x * 0.5f, rect.position.y + rect.size.y * 0.5f },
            fontSize, textColor, true, true);
        return hover;
    }

    struct PlaySnapshot {
        Board board;
        Tetromino active;
        int holdType = -1;
        bool holdUsed = false;
        std::deque<int> playQueue;
        std::deque<int> solverQueue;
        std::vector<OpenerStep> remaining;
        int currentPhase = 0;
    };

    struct RecordSnapshot {
        Board board;
        std::vector<OpenerStep> steps;
        int phase = 0;
        int activeType = 0;
    };

    struct AppState {
        AppScreen screen = AppScreen::Menu;
        FontHolder fh;
        Settings settings;
        std::mt19937 rng{ std::random_device{}() };

        std::vector<Opener> openers;
        int menuPage = 0;
        std::string menuStatus;

        // Settings state
        int rebindingAction = -1;

        // Record mode state
        Board recBoard;
        Tetromino recActive;
        std::vector<OpenerStep> recSteps;
        std::vector<RecordSnapshot> recHistory;
        int recPhase = 0;
        std::string recName = "My Opener";
        bool recEditingName = false;
        std::string recStatus;

        // Training / Play mode state
        TrainMode trainMode = TrainMode::EasyHints;
        Board playBoard;
        Tetromino playActive;
        int holdType = -1;
        bool holdUsed = false;
        std::deque<int> playQueue;   // Очередь с визуальным хвостом (для NEXT и Hold на последней фигуре)
        std::deque<int> solverQueue; // Строго оставшиеся фигуры текущего бэга (для решателя)
        std::vector<OpenerStep> remainingSteps;
        int currentPhase = 0;
        std::vector<PlaySnapshot> playHistory;

        std::vector<const Opener*> activeOpeners;
        int roundCursor = 0;
        const Opener* currentOpener = nullptr;
        bool currentQueueExclusive = false;
        bool currentQueueValid = true;

        int completedRounds = 0;
        int streak = 0;
        std::string trainFeedback;
        sf::Color feedbackColor = sf::Color::White;
        float feedbackTimer = 0.f;
        float roundWinTimer = 0.f;
        float borderFlashTimer = 0.f;
        sf::Color borderFlashColor = sf::Color::White;

        // Input movement timers
        int moveDir = 0;
        float dasTimer = 0.f;
        float arrTimer = 0.f;
        float softDropTimer = 0.f;

        void clearInputTimers() {
            moveDir = 0;
            dasTimer = 0.f;
            arrTimer = 0.f;
            softDropTimer = 0.f;
        }

        // ---------- RECORD MODE ----------
        std::array<bool, 7> recUsedInCurrentBag() const {
            std::array<bool, 7> used{};
            size_t bagStart = (recSteps.size() / 7) * 7;
            for (size_t i = bagStart; i < recSteps.size(); ++i) {
                if (recSteps[i].type >= 0 && recSteps[i].type < 7) {
                    used[recSteps[i].type] = true;
                }
            }
            return used;
        }

        void recPickFirstUnused() {
            auto used = recUsedInCurrentBag();
            for (int t = 0; t < 7; ++t) {
                if (!used[t]) {
                    recActive.spawn(t);
                    return;
                }
            }
            recActive.spawn(0);
        }

        void recSelectPiece(int t) {
            if (t < 0 || t >= 7) return;
            auto used = recUsedInCurrentBag();
            if (used[t]) {
                int bagNum = static_cast<int>(recSteps.size() / 7) + 1;
                recStatus = PIECE_NAMES[t] + " already used in Bag " + std::to_string(bagNum) + "!";
                return;
            }
            recActive.spawn(t);
        }

        void startRecord() {
            screen = AppScreen::Record;
            recBoard.clear();
            recSteps.clear();
            recHistory.clear();
            recPhase = 0;
            recName = "Opener " + std::to_string(openers.size() + 1);
            recEditingName = false;
            recStatus = "1 piece of each type per 7-bag";
            recActive.spawn(PIECE_I);
            clearInputTimers();
        }

        void recHardDrop() {
            recHistory.push_back({ recBoard, recSteps, recPhase, recActive.type });

            recActive.y = recBoard.getGhostY(recActive);
            auto cells = OpenerSolver::getPieceCells(recActive.type, recActive.rot, recActive.x, recActive.y);
            recSteps.push_back({ recActive.type, recActive.rot, recActive.x, recActive.y, cells, recPhase });

            recBoard.lockPiece(recActive);
            int cleared = recBoard.clearLines();
            if (cleared > 0) ++recPhase;

            recPickFirstUnused();
            if (recSteps.size() % 7 == 0) {
                int finishedBag = static_cast<int>(recSteps.size() / 7);
                recStatus = "Bag " + std::to_string(finishedBag) + " complete! Save or build Bag " + std::to_string(finishedBag + 1);
            }
            else {
                recStatus = "Recorded " + std::to_string(recSteps.size()) + " piece(s)";
            }
        }

        void recUndo() {
            if (recHistory.empty()) return;
            const auto& snap = recHistory.back();
            recBoard = snap.board;
            recSteps = snap.steps;
            recPhase = snap.phase;
            recActive.spawn(snap.activeType);
            recHistory.pop_back();
            recStatus = "Undid last piece";
        }

        void recSaveOpener() {
            if (recSteps.empty()) {
                recStatus = "Place at least 1 piece first!";
                return;
            }
            Opener op;
            op.name = recName.empty() ? ("Opener " + std::to_string(openers.size() + 1)) : recName;
            op.enabled = true;
            op.steps = recSteps;

            OpenerSolver::computeValidQueues(op, rng);
            OpenerStorage::saveOne(op);

            openers.push_back(op);
            menuPage = std::max(0, (static_cast<int>(openers.size()) - 1) / 7);

            std::ostringstream oss;
            oss << "Saved '" << op.name << "' (" << op.validCount << "/" << op.totalTested
                << " = " << std::fixed << std::setprecision(2) << op.validBagPercent << "%)";
            menuStatus = oss.str();
            screen = AppScreen::Menu;
            clearInputTimers();
        }

        // ---------- TRAINING / SANDBOX ----------
        void refreshActiveOpeners() {
            activeOpeners.clear();
            for (const auto& op : openers) {
                if (op.enabled && !op.steps.empty()) {
                    activeOpeners.push_back(&op);
                }
            }
        }

        void refillVisualTail() {
            while (playQueue.size() < 14) {
                std::array<int, 7> bag = { 0, 1, 2, 3, 4, 5, 6 };
                std::shuffle(bag.begin(), bag.end(), rng);
                for (int p : bag) playQueue.push_back(p);
            }
        }

        bool activeHasReachableTarget() const {
            for (const auto& st : remainingSteps) {
                if (st.phase == currentPhase && st.type == playActive.type &&
                    OpenerSolver::isPlacementReachable(playBoard.grid, st)) {
                    return true;
                }
            }
            return false;
        }

        void startTraining(TrainMode mode) {
            trainMode = mode;
            completedRounds = 0;
            streak = 0;
            roundCursor = 0;

            if (mode != TrainMode::FreeSandbox) {
                refreshActiveOpeners();
                if (activeOpeners.empty()) {
                    menuStatus = "Enable at least 1 opener first!";
                    return;
                }
            }

            screen = AppScreen::Train;
            startNextRound();
        }

        void startNextRound() {
            playBoard.clear();
            playQueue.clear();
            solverQueue.clear();
            playHistory.clear();
            holdType = -1;
            holdUsed = false;
            roundWinTimer = 0.f;
            borderFlashTimer = 0.f;
            clearInputTimers();

            if (trainMode == TrainMode::FreeSandbox) {
                currentOpener = nullptr;
                remainingSteps.clear();
                currentPhase = 0;
                refillVisualTail();
                playSpawnNext();
                trainFeedback = "Free 0G SRS+ Sandbox";
                feedbackColor = sf::Color(180, 200, 255);
                feedbackTimer = 2.f;
                return;
            }

            refreshActiveOpeners();
            if (activeOpeners.empty()) {
                screen = AppScreen::Menu;
                return;
            }

            currentOpener = activeOpeners[roundCursor % activeOpeners.size()];
            ++roundCursor;

            auto q = OpenerSolver::generateTrainingQueue(*currentOpener, activeOpeners, rng, currentQueueExclusive, currentQueueValid);
            for (int p : q) {
                playQueue.push_back(p);
                solverQueue.push_back(p);
            }
            refillVisualTail();

            remainingSteps = currentOpener->steps;
            currentPhase = OpenerSolver::minPhase(remainingSteps);
            playSpawnNext();

            if (!currentQueueValid) {
                trainFeedback = "No valid 7-bag found for this opener!";
                feedbackColor = sf::Color(255, 180, 70);
                feedbackTimer = 2.5f;
            }
            else if (trainMode == TrainMode::EasyHints) {
                trainFeedback = "Goal: " + currentOpener->name;
                feedbackColor = sf::Color(200, 210, 230);
                feedbackTimer = 2.5f;
            }
            else {
                trainFeedback = currentQueueExclusive ? "Exclusive queue! Guess & build" : "Build the opener!";
                feedbackColor = sf::Color(180, 220, 255);
                feedbackTimer = 2.0f;
            }
        }

        void restartSameRound() {
            if (trainMode == TrainMode::FreeSandbox) {
                startNextRound();
                return;
            }
            if (roundCursor > 0) --roundCursor;
            streak = 0;
            startNextRound();
        }

        void playSpawnNext() {
            refillVisualTail();
            int nxt = playQueue.front();
            playQueue.pop_front();
            if (!solverQueue.empty()) solverQueue.pop_front();
            refillVisualTail();

            playActive.spawn(nxt);
            holdUsed = false;

            if (!playBoard.canPlace(playActive.type, playActive.rot, playActive.x, playActive.y)) {
                restartSameRound();
            }
        }

        PlaySnapshot capturePlaySnapshot() const {
            return { playBoard, playActive, holdType, holdUsed, playQueue, solverQueue, remainingSteps, currentPhase };
        }

        void restorePlaySnapshot(const PlaySnapshot& snap) {
            playBoard = snap.board;
            playActive = snap.active;
            holdType = snap.holdType;
            holdUsed = snap.holdUsed;
            playQueue = snap.playQueue;
            solverQueue = snap.solverQueue;
            remainingSteps = snap.remaining;
            currentPhase = snap.currentPhase;
        }

        void playManualUndo() {
            if (trainMode == TrainMode::HardRestart || roundWinTimer > 0.f) return;
            if (playHistory.empty()) return;
            restorePlaySnapshot(playHistory.back());
            playHistory.pop_back();
            trainFeedback = "Undone";
            feedbackColor = sf::Color(200, 200, 220);
            feedbackTimer = 1.0f;
        }

        void playHold() {
            if (holdUsed || roundWinTimer > 0.f) return;
            if (trainMode != TrainMode::HardRestart) {
                playHistory.push_back(capturePlaySnapshot());
                if (playHistory.size() > 200) playHistory.erase(playHistory.begin());
            }

            int cur = playActive.type;
            if (holdType == -1) {
                holdType = cur;
                playSpawnNext();
            }
            else {
                int sw = holdType;
                holdType = cur;
                playActive.spawn(sw);
            }
            holdUsed = true;
        }

        void triggerMistake(const PlaySnapshot& preDropSnap, const std::string& reason) {
            borderFlashColor = sf::Color(240, 65, 65);
            borderFlashTimer = 0.35f;

            if (trainMode == TrainMode::HardRestart) {
                streak = 0;
                trainFeedback = "MISTAKE! Restarting...";
                feedbackColor = sf::Color(255, 95, 95);
                feedbackTimer = 1.6f;
                restartSameRound();
                return;
            }

            restorePlaySnapshot(preDropSnap);

            // Если фигура в руках вообще не может быть поставлена сейчас и заблокирован Hold, откатим также Hold
            if (holdUsed && currentOpener != nullptr && !activeHasReachableTarget() && !playHistory.empty()) {
                restorePlaySnapshot(playHistory.back());
                playHistory.pop_back();
            }

            if (!holdUsed && currentOpener != nullptr && !activeHasReachableTarget()) {
                trainFeedback = "Use Hold (" + Settings::scanName(settings.keys[ACT_HOLD]) + ") first!";
            }
            else {
                trainFeedback = reason;
            }
            feedbackColor = sf::Color(255, 110, 100);
            feedbackTimer = 1.7f;
        }

        void playHardDrop() {
            if (roundWinTimer > 0.f) {
                startNextRound();
                return;
            }

            PlaySnapshot preDropSnap = capturePlaySnapshot();
            playActive.y = playBoard.getGhostY(playActive);

            if (trainMode == TrainMode::FreeSandbox) {
                playHistory.push_back(preDropSnap);
                playBoard.lockPiece(playActive);
                playBoard.clearLines();
                playSpawnNext();
                return;
            }

            auto lockedCells = OpenerSolver::getPieceCells(playActive.type, playActive.rot, playActive.x, playActive.y);
            int matchIdx = -1;
            for (int i = 0; i < static_cast<int>(remainingSteps.size()); ++i) {
                if (remainingSteps[i].phase == currentPhase &&
                    remainingSteps[i].type == playActive.type &&
                    remainingSteps[i].cells == lockedCells) {
                    matchIdx = i;
                    break;
                }
            }

            if (matchIdx == -1) {
                triggerMistake(preDropSnap, "Wrong spot! Try again");
                return;
            }

            Grid nextGrid = playBoard.grid;
            std::vector<OpenerStep> nextRem = remainingSteps;
            if (!OpenerSolver::tryApplyStep(nextGrid, nextRem, matchIdx)) {
                triggerMistake(preDropSnap, "Line clear order broken!");
                return;
            }

            // Проверяем достраиваемость строго по solverQueue (без подглядывания в хвост)
            if (!nextRem.empty()) {
                std::vector<int> qVec(solverQueue.begin(), solverQueue.end());
                if (!OpenerSolver::canBuildFromState(nextGrid, nextRem, qVec, holdType)) {
                    triggerMistake(preDropSnap, "Blocked remaining opener!");
                    return;
                }
            }

            if (trainMode != TrainMode::HardRestart) {
                playHistory.push_back(preDropSnap);
                if (playHistory.size() > 200) playHistory.erase(playHistory.begin());
            }

            playBoard.grid = nextGrid;
            remainingSteps = std::move(nextRem);

            if (remainingSteps.empty()) {
                ++completedRounds;
                ++streak;
                borderFlashColor = sf::Color(65, 230, 120);
                borderFlashTimer = 0.5f;
                roundWinTimer = 0.55f;
                trainFeedback = "COMPLETE! (" + currentOpener->name + ")";
                feedbackColor = sf::Color(90, 245, 140);
                feedbackTimer = 2.0f;
                return;
            }

            currentPhase = OpenerSolver::minPhase(remainingSteps);
            playSpawnNext();
        }

        void handleGameplayAction(GameAction act, bool isRecord) {
            Board& b = isRecord ? recBoard : playBoard;
            Tetromino& t = isRecord ? recActive : playActive;

            switch (act) {
            case ACT_LEFT:
                t.move(-1, 0, b);
                moveDir = -1;
                dasTimer = 0.f;
                arrTimer = 0.f;
                break;
            case ACT_RIGHT:
                t.move(1, 0, b);
                moveDir = 1;
                dasTimer = 0.f;
                arrTimer = 0.f;
                break;
            case ACT_SOFT_DROP:
                if (settings.sdfMs == 0) {
                    t.y = b.getGhostY(t);
                }
                else {
                    t.move(0, 1, b);
                    softDropTimer = 0.f;
                }
                break;
            case ACT_HARD_DROP:
                if (isRecord) recHardDrop();
                else playHardDrop();
                break;
            case ACT_CW:
                t.rotate(+1, b);
                break;
            case ACT_CCW:
                t.rotate(-1, b);
                break;
            case ACT_180:
                t.rotate(2, b);
                break;
            case ACT_HOLD:
                if (!isRecord) playHold();
                break;
            case ACT_UNDO:
                if (isRecord) recUndo();
                else playManualUndo();
                break;
            case ACT_RESET:
                if (isRecord) startRecord();
                else restartSameRound();
                break;
            default:
                break;
            }
        }

        void stepMovement(float dt, bool isRecord) {
            Board& b = isRecord ? recBoard : playBoard;
            Tetromino& t = isRecord ? recActive : playActive;

            if (moveDir != 0) {
                dasTimer += dt;
                if (dasTimer >= settings.dasSec()) {
                    if (settings.arrMs == 0) {
                        while (t.move(moveDir, 0, b)) {}
                    }
                    else {
                        arrTimer += dt;
                        float arr = settings.arrSec();
                        while (arrTimer >= arr) {
                            arrTimer -= arr;
                            if (!t.move(moveDir, 0, b)) break;
                        }
                    }
                }
            }

            if (sf::Keyboard::isKeyPressed(settings.keys[ACT_SOFT_DROP])) {
                if (settings.sdfMs == 0) {
                    t.y = b.getGhostY(t);
                }
                else {
                    softDropTimer += dt;
                    float sdf = settings.sdfSec();
                    while (softDropTimer >= sdf) {
                        softDropTimer -= sdf;
                        if (!t.move(0, 1, b)) break;
                    }
                }
            }
            else {
                softDropTimer = 0.f;
            }
        }
    };

    // ---------- ОТРИСОВКА ЭКРАНОВ ----------

    void drawMenuScreen(AppState& app, sf::RenderWindow& win, sf::Vector2f mousePos,
        std::vector<std::pair<sf::FloatRect, int>>& outCheckboxes,
        std::vector<std::pair<sf::FloatRect, int>>& outDeletes,
        sf::FloatRect& outPrevPage, sf::FloatRect& outNextPage,
        sf::FloatRect& outAddOpener,
        std::array<sf::FloatRect, 4>& outModeBtns,
        sf::FloatRect& outSettingsBtn, sf::FloatRect& outExitBtn)
    {
        sf::Vector2u ws = win.getSize();
        float W = static_cast<float>(ws.x);
        float H = static_cast<float>(ws.y);
        float sc = std::clamp(H / 900.f, 0.70f, 1.35f);

        drawText(win, app.fh, "OPENER HELPER // SRS+", { W * 0.5f, 44.f * sc },
            static_cast<unsigned int>(34 * sc), sf::Color(235, 240, 255), true, true);

        if (!app.menuStatus.empty()) {
            drawText(win, app.fh, app.menuStatus, { W * 0.5f, 84.f * sc },
                static_cast<unsigned int>(18 * sc), sf::Color(135, 225, 165), true, true);
        }

        float panelW = std::min(560.f * sc, W * 0.44f);
        float panelH = H - 180.f * sc;
        float leftX = W * 0.5f - panelW - 22.f * sc;
        float rightX = W * 0.5f + 22.f * sc;
        float topY = 115.f * sc;

        // Левая панель: список опенеров
        sf::RectangleShape leftPanel({ panelW, panelH });
        leftPanel.setPosition({ leftX, topY });
        leftPanel.setFillColor(sf::Color(18, 20, 28));
        leftPanel.setOutlineThickness(2.f);
        leftPanel.setOutlineColor(sf::Color(65, 70, 95));
        win.draw(leftPanel);

        drawText(win, app.fh, "OPENERS (folder: openers/*.txt)", { leftX + 20.f * sc, topY + 18.f * sc },
            static_cast<unsigned int>(19 * sc), sf::Color(210, 220, 245));

        outCheckboxes.clear();
        outDeletes.clear();

        const int perPage = 7;
        int total = static_cast<int>(app.openers.size());
        int maxPage = std::max(0, (total - 1) / perPage);
        app.menuPage = std::clamp(app.menuPage, 0, maxPage);

        int startIdx = app.menuPage * perPage;
        int endIdx = std::min(total, startIdx + perPage);

        float rowH = 58.f * sc;
        float rowGap = 10.f * sc;
        float listY = topY + 56.f * sc;

        for (int i = startIdx; i < endIdx; ++i) {
            float y = listY + (i - startIdx) * (rowH + rowGap);
            const Opener& op = app.openers[i];

            sf::RectangleShape row({ panelW - 36.f * sc, rowH });
            row.setPosition({ leftX + 18.f * sc, y });
            row.setFillColor(op.enabled ? sf::Color(30, 36, 52) : sf::Color(24, 25, 34));
            row.setOutlineThickness(1.5f);
            row.setOutlineColor(op.enabled ? sf::Color(90, 145, 235) : sf::Color(55, 58, 75));
            win.draw(row);

            sf::FloatRect cbRect({ leftX + 30.f * sc, y + (rowH - 28.f * sc) * 0.5f }, { 28.f * sc, 28.f * sc });
            drawButton(win, app.fh, cbRect, op.enabled ? "V" : "", mousePos, static_cast<unsigned int>(18 * sc),
                op.enabled ? sf::Color(55, 130, 230) : sf::Color(25, 27, 36),
                sf::Color(130, 145, 185));
            outCheckboxes.push_back({ cbRect, i });

            drawText(win, app.fh, op.name, { leftX + 72.f * sc, y + 10.f * sc },
                static_cast<unsigned int>(18 * sc), sf::Color::White);

            std::ostringstream info;
            info << op.steps.size() << " pcs  |  " << op.validCount << "/" << op.totalTested
                << " (" << std::fixed << std::setprecision(2) << op.validBagPercent << "%)";
            drawText(win, app.fh, info.str(), { leftX + 72.f * sc, y + 34.f * sc },
                static_cast<unsigned int>(14 * sc), sf::Color(155, 170, 200));

            sf::FloatRect delRect({ leftX + panelW - 76.f * sc, y + (rowH - 34.f * sc) * 0.5f }, { 44.f * sc, 34.f * sc });
            drawButton(win, app.fh, delRect, "Del", mousePos, static_cast<unsigned int>(14 * sc),
                sf::Color(85, 35, 40), sf::Color(170, 80, 90));
            outDeletes.push_back({ delRect, i });
        }

        float bottomListY = topY + panelH - 110.f * sc;
        outPrevPage = sf::FloatRect({ leftX + 18.f * sc, bottomListY }, { 80.f * sc, 36.f * sc });
        outNextPage = sf::FloatRect({ leftX + panelW - 98.f * sc, bottomListY }, { 80.f * sc, 36.f * sc });
        if (maxPage > 0) {
            drawButton(win, app.fh, outPrevPage, "< Prev", mousePos, static_cast<unsigned int>(15 * sc));
            drawText(win, app.fh, "Page " + std::to_string(app.menuPage + 1) + "/" + std::to_string(maxPage + 1),
                { leftX + panelW * 0.5f, bottomListY + 18.f * sc }, static_cast<unsigned int>(15 * sc), sf::Color(180, 190, 215), true, true);
            drawButton(win, app.fh, outNextPage, "Next >", mousePos, static_cast<unsigned int>(15 * sc));
        }
        else {
            outPrevPage = sf::FloatRect();
            outNextPage = sf::FloatRect();
        }

        outAddOpener = sf::FloatRect({ leftX + 18.f * sc, topY + panelH - 62.f * sc }, { panelW - 36.f * sc, 46.f * sc });
        drawButton(win, app.fh, outAddOpener, "+ Record New Opener", mousePos, static_cast<unsigned int>(20 * sc),
            sf::Color(40, 110, 75), sf::Color(85, 200, 135));

        // Правая панель: режимы и настройки
        sf::RectangleShape rightPanel({ panelW, panelH });
        rightPanel.setPosition({ rightX, topY });
        rightPanel.setFillColor(sf::Color(18, 20, 28));
        rightPanel.setOutlineThickness(2.f);
        rightPanel.setOutlineColor(sf::Color(65, 70, 95));
        win.draw(rightPanel);

        drawText(win, app.fh, "TRAINING MODES", { rightX + 22.f * sc, topY + 18.f * sc },
            static_cast<unsigned int>(20 * sc), sf::Color(210, 220, 245));

        const std::array<std::string, 4> modeTitles = {
            "Mode 1: Easy (Gray Hints)",
            "Mode 2: Medium (Auto-Undo)",
            "Mode 3: Hard (Restart on Error)",
            "Free Practice (0G Sandbox)"
        };
        const std::array<std::string, 4> modeDescs = {
            "Targets highlighted in gray on the board",
            "No hints; mistakes auto-undo so you can retry",
            "No hints; any mistake restarts the round",
            "Test SRS+ kicks freely without opener checks"
        };
        const std::array<sf::Color, 4> modeAccents = {
            sf::Color(55, 115, 75),
            sf::Color(55, 95, 145),
            sf::Color(135, 55, 60),
            sf::Color(70, 70, 95)
        };

        float btnH = 74.f * sc;
        float btnGap = 14.f * sc;
        for (int m = 0; m < 4; ++m) {
            float by = topY + 60.f * sc + m * (btnH + btnGap);
            outModeBtns[m] = sf::FloatRect({ rightX + 20.f * sc, by }, { panelW - 40.f * sc, btnH });
            drawButton(win, app.fh, outModeBtns[m], "", mousePos, 18, modeAccents[m], sf::Color(125, 135, 165));
            drawText(win, app.fh, modeTitles[m], { rightX + 36.f * sc, by + 13.f * sc },
                static_cast<unsigned int>(19 * sc), sf::Color::White);
            drawText(win, app.fh, modeDescs[m], { rightX + 36.f * sc, by + 42.f * sc },
                static_cast<unsigned int>(14 * sc), sf::Color(210, 215, 230));
        }

        int enabledCount = 0;
        for (const auto& op : app.openers) if (op.enabled) ++enabledCount;
        std::string multiInfo = (enabledCount > 1)
            ? ("Multi-opener active (" + std::to_string(enabledCount) + "): exclusive queues per round")
            : ("Selected openers: " + std::to_string(enabledCount));
        drawText(win, app.fh, multiInfo, { rightX + 22.f * sc, topY + 60.f * sc + 4 * (btnH + btnGap) + 6.f * sc },
            static_cast<unsigned int>(15 * sc), sf::Color(150, 200, 255));

        float bottomRightY = topY + panelH - 62.f * sc;
        float halfW = (panelW - 52.f * sc) * 0.5f;
        outSettingsBtn = sf::FloatRect({ rightX + 20.f * sc, bottomRightY }, { halfW, 46.f * sc });
        outExitBtn = sf::FloatRect({ rightX + 32.f * sc + halfW, bottomRightY }, { halfW, 46.f * sc });

        drawButton(win, app.fh, outSettingsBtn, "Controls & Tuning", mousePos, static_cast<unsigned int>(18 * sc),
            sf::Color(55, 65, 95), sf::Color(120, 140, 195));
        drawButton(win, app.fh, outExitBtn, "Exit (Esc)", mousePos, static_cast<unsigned int>(18 * sc),
            sf::Color(70, 40, 45), sf::Color(160, 90, 95));
    }

    struct SettingsHitboxes {
        std::array<sf::FloatRect, 12> tuningBtns;
        std::array<sf::FloatRect, ACT_COUNT> keyBtns;
        sf::FloatRect defaultsBtn;
        sf::FloatRect backBtn;
    };

    SettingsHitboxes drawSettingsScreen(AppState& app, sf::RenderWindow& win, sf::Vector2f mousePos) {
        SettingsHitboxes hb;
        sf::Vector2u ws = win.getSize();
        float W = static_cast<float>(ws.x);
        float H = static_cast<float>(ws.y);
        float sc = std::clamp(H / 900.f, 0.70f, 1.35f);

        drawText(win, app.fh, "CONTROLS & TUNING", { W * 0.5f, 44.f * sc },
            static_cast<unsigned int>(32 * sc), sf::Color(235, 240, 255), true, true);

        float panelW = std::min(780.f * sc, W * 0.85f);
        float px = (W - panelW) * 0.5f;
        float py = 86.f * sc;
        float ph = H - 130.f * sc;

        sf::RectangleShape panel({ panelW, ph });
        panel.setPosition({ px, py });
        panel.setFillColor(sf::Color(18, 20, 28));
        panel.setOutlineThickness(2.f);
        panel.setOutlineColor(sf::Color(70, 75, 100));
        win.draw(panel);

        const std::array<std::string, 3> tNames = {
            "DAS (Delayed Auto Shift)",
            "ARR (Auto Repeat Rate)",
            "SDF (0 = INF Sonic Drop)"
        };
        const std::array<std::string, 3> tVals = {
            std::to_string(app.settings.dasMs) + " ms",
            app.settings.arrMs == 0 ? "0 ms (INF)" : (std::to_string(app.settings.arrMs) + " ms"),
            app.settings.sdfMs == 0 ? "INF (Sonic)" : (std::to_string(app.settings.sdfMs) + " ms")
        };
        const std::array<std::string, 4> stepLabels = { "-5", "-1", "+1", "+5" };

        float rowY = py + 22.f * sc;
        for (int r = 0; r < 3; ++r) {
            drawText(win, app.fh, tNames[r], { px + 28.f * sc, rowY + 8.f * sc },
                static_cast<unsigned int>(18 * sc), sf::Color(220, 225, 245));

            float ctrlX = px + panelW - 360.f * sc;
            for (int b = 0; b < 2; ++b) {
                sf::FloatRect br({ ctrlX + b * 52.f * sc, rowY }, { 46.f * sc, 34.f * sc });
                drawButton(win, app.fh, br, stepLabels[b], mousePos, static_cast<unsigned int>(16 * sc));
                hb.tuningBtns[r * 4 + b] = br;
            }
            drawText(win, app.fh, tVals[r], { ctrlX + 165.f * sc, rowY + 17.f * sc },
                static_cast<unsigned int>(17 * sc), sf::Color(135, 220, 255), true, true);
            for (int b = 2; b < 4; ++b) {
                sf::FloatRect br({ ctrlX + 230.f * sc + (b - 2) * 52.f * sc, rowY }, { 46.f * sc, 34.f * sc });
                drawButton(win, app.fh, br, stepLabels[b], mousePos, static_cast<unsigned int>(16 * sc));
                hb.tuningBtns[r * 4 + b] = br;
            }
            rowY += 44.f * sc;
        }

        sf::RectangleShape div({ panelW - 56.f * sc, 2.f });
        div.setPosition({ px + 28.f * sc, rowY + 8.f * sc });
        div.setFillColor(sf::Color(50, 55, 75));
        win.draw(div);

        float keyTop = rowY + 26.f * sc;
        float colW = (panelW - 84.f * sc) * 0.5f;
        float keyRowH = 44.f * sc;

        for (int i = 0; i < ACT_COUNT; ++i) {
            int col = i / 5;
            int row = i % 5;
            float bx = px + 28.f * sc + col * (colW + 28.f * sc);
            float by = keyTop + row * (keyRowH + 10.f * sc);

            drawText(win, app.fh, ACTION_LABELS[i], { bx, by + 11.f * sc },
                static_cast<unsigned int>(17 * sc), sf::Color(215, 220, 238));

            bool waiting = (app.rebindingAction == i);
            std::string keyText = waiting ? "Press Key..." : Settings::scanName(app.settings.keys[i]);
            sf::FloatRect kr({ bx + colW - 140.f * sc, by }, { 140.f * sc, 36.f * sc });
            drawButton(win, app.fh, kr, keyText, mousePos, static_cast<unsigned int>(16 * sc),
                waiting ? sf::Color(140, 100, 30) : sf::Color(35, 42, 62),
                waiting ? sf::Color(255, 200, 80) : sf::Color(90, 105, 145));
            hb.keyBtns[i] = kr;
        }

        float bottomY = py + ph - 60.f * sc;
        hb.defaultsBtn = sf::FloatRect({ px + 28.f * sc, bottomY }, { 190.f * sc, 42.f * sc });
        hb.backBtn = sf::FloatRect({ px + panelW - 218.f * sc, bottomY }, { 190.f * sc, 42.f * sc });

        drawButton(win, app.fh, hb.defaultsBtn, "Reset Defaults", mousePos, static_cast<unsigned int>(17 * sc),
            sf::Color(80, 45, 50), sf::Color(165, 95, 100));
        drawButton(win, app.fh, hb.backBtn, "Save & Back", mousePos, static_cast<unsigned int>(17 * sc),
            sf::Color(45, 105, 75), sf::Color(90, 195, 135));

        return hb;
    }

    struct RecordHitboxes {
        sf::FloatRect nameBox;
        std::array<sf::FloatRect, 7> pieceBtns;
        sf::FloatRect undoBtn;
        sf::FloatRect clearBtn;
        sf::FloatRect saveBtn;
        sf::FloatRect backBtn;
    };

    RecordHitboxes drawRecordScreen(AppState& app, sf::RenderWindow& win, sf::Vector2f mousePos) {
        RecordHitboxes hb;
        Layout lay = computeLayout(win.getSize());
        float sc = lay.uiScale;

        app.recBoard.drawBoardAndBlocks(win, lay, sf::Color(100, 185, 135));
        app.recBoard.drawActiveAndGhost(win, lay, app.recActive);

        drawText(win, app.fh, "RECORD OPENER", { lay.boardX + BOARD_WIDTH * lay.tile * 0.5f, lay.boardY - 40.f * sc },
            static_cast<unsigned int>(26 * sc), sf::Color(135, 235, 175), true, true);

        // Левая панель: палитра фигур (1..7) со строгим ограничением 7-bag
        float leftPanelW = 250.f * sc;
        float leftX = std::max(24.f, lay.boardX - leftPanelW - 32.f * sc);

        int bagNum = static_cast<int>(app.recSteps.size() / 7) + 1;
        int inBag = static_cast<int>(app.recSteps.size() % 7);
        drawText(win, app.fh, "Bag " + std::to_string(bagNum) + " (" + std::to_string(inBag) + "/7) - keys 1-7:",
            { leftX, lay.boardY }, static_cast<unsigned int>(16 * sc), sf::Color(200, 210, 235));

        auto usedInBag = app.recUsedInCurrentBag();
        for (int t = 0; t < 7; ++t) {
            float by = lay.boardY + 30.f * sc + t * 56.f * sc;
            sf::FloatRect br({ leftX, by }, { leftPanelW, 48.f * sc });
            bool used = usedInBag[t];
            bool active = (!used && app.recActive.type == t);

            sf::Color fill = used ? sf::Color(18, 18, 24) : (active ? sf::Color(48, 60, 88) : sf::Color(24, 26, 36));
            sf::Color border = used ? sf::Color(45, 45, 55) : (active ? PIECE_COLORS[t] : sf::Color(70, 75, 95));

            drawButton(win, app.fh, br, "", mousePos, 16, fill, border, sf::Color::White, used);
            drawMiniPieceInBox(win, t, { leftX + 8.f * sc, by + 4.f * sc }, { 56.f * sc, 40.f * sc }, 11.f * sc, used);

            std::string label = std::to_string(t + 1) + ": " + PIECE_NAMES[t] + (used ? "   [USED]" : "   [READY]");
            drawText(win, app.fh, label, { leftX + 72.f * sc, by + 24.f * sc },
                static_cast<unsigned int>(15 * sc), used ? sf::Color(110, 110, 125) : sf::Color::White, false, true);
            hb.pieceBtns[t] = br;
        }

        // Правая панель: имя, действия, сохранение
        float rightX = lay.boardX + BOARD_WIDTH * lay.tile + 32.f * sc;
        float rightW = 290.f * sc;

        drawText(win, app.fh, "Opener Name (click to edit):", { rightX, lay.boardY },
            static_cast<unsigned int>(16 * sc), sf::Color(200, 210, 235));

        hb.nameBox = sf::FloatRect({ rightX, lay.boardY + 28.f * sc }, { rightW, 42.f * sc });
        std::string shownName = app.recName + (app.recEditingName ? "_" : "");
        drawButton(win, app.fh, hb.nameBox, shownName, mousePos, static_cast<unsigned int>(18 * sc),
            app.recEditingName ? sf::Color(40, 48, 70) : sf::Color(24, 26, 36),
            app.recEditingName ? sf::Color(135, 190, 255) : sf::Color(80, 85, 110));

        drawText(win, app.fh, "Pieces: " + std::to_string(app.recSteps.size()) + "  |  Phase: " + std::to_string(app.recPhase + 1),
            { rightX, lay.boardY + 84.f * sc }, static_cast<unsigned int>(17 * sc), sf::Color(180, 210, 255));

        hb.undoBtn = sf::FloatRect({ rightX, lay.boardY + 124.f * sc }, { rightW, 42.f * sc });
        hb.clearBtn = sf::FloatRect({ rightX, lay.boardY + 176.f * sc }, { rightW, 42.f * sc });
        hb.saveBtn = sf::FloatRect({ rightX, lay.boardY + 242.f * sc }, { rightW, 50.f * sc });
        hb.backBtn = sf::FloatRect({ rightX, lay.boardY + 306.f * sc }, { rightW, 42.f * sc });

        drawButton(win, app.fh, hb.undoBtn, "Undo Step (" + Settings::scanName(app.settings.keys[ACT_UNDO]) + ")", mousePos, static_cast<unsigned int>(16 * sc));
        drawButton(win, app.fh, hb.clearBtn, "Clear Board (" + Settings::scanName(app.settings.keys[ACT_RESET]) + ")", mousePos, static_cast<unsigned int>(16 * sc),
            sf::Color(70, 38, 42), sf::Color(150, 80, 85));
        drawButton(win, app.fh, hb.saveBtn, "Save Opener", mousePos, static_cast<unsigned int>(20 * sc),
            sf::Color(40, 115, 75), sf::Color(85, 205, 135));
        drawButton(win, app.fh, hb.backBtn, "Cancel / Menu (Esc)", mousePos, static_cast<unsigned int>(16 * sc));

        if (!app.recStatus.empty()) {
            drawText(win, app.fh, app.recStatus, { rightX, lay.boardY + 372.f * sc },
                static_cast<unsigned int>(15 * sc), sf::Color(155, 225, 175));
        }

        return hb;
    }

    struct TrainHitboxes {
        sf::FloatRect menuBtn;
        sf::FloatRect resetBtn;
    };

    TrainHitboxes drawTrainScreen(AppState& app, sf::RenderWindow& win, sf::Vector2f mousePos) {
        TrainHitboxes hb;
        Layout lay = computeLayout(win.getSize());
        float sc = lay.uiScale;

        sf::Color borderColor = sf::Color(110, 115, 140);
        if (app.borderFlashTimer > 0.f) {
            borderColor = app.borderFlashColor;
        }

        app.playBoard.drawBoardAndBlocks(win, lay, borderColor);

        if (app.trainMode == TrainMode::EasyHints && app.currentOpener != nullptr) {
            app.playBoard.drawHints(win, lay, app.remainingSteps, app.currentPhase, app.playActive.type);
        }

        if (app.roundWinTimer <= 0.f) {
            app.playBoard.drawActiveAndGhost(win, lay, app.playActive);
        }

        app.playBoard.drawHoldPanel(win, lay, app.holdType, app.holdUsed);
        app.playBoard.drawNextPanel(win, lay, app.playQueue);

        std::string modeLabel = "SANDBOX (0G SRS+)";
        if (app.trainMode == TrainMode::EasyHints) modeLabel = "MODE 1: EASY (GRAY HINTS)";
        else if (app.trainMode == TrainMode::MediumUndo) modeLabel = "MODE 2: MEDIUM (AUTO-UNDO)";
        else if (app.trainMode == TrainMode::HardRestart) modeLabel = "MODE 3: HARD (RESTART)";

        float centerX = lay.boardX + BOARD_WIDTH * lay.tile * 0.5f;
        drawText(win, app.fh, modeLabel, { centerX, lay.boardY - 46.f * sc },
            static_cast<unsigned int>(22 * sc), sf::Color(225, 230, 250), true, true);

        if (app.feedbackTimer > 0.f && !app.trainFeedback.empty()) {
            drawText(win, app.fh, app.trainFeedback, { centerX, lay.boardY - 18.f * sc },
                static_cast<unsigned int>(17 * sc), app.feedbackColor, true, true);
        }
        else if (app.trainMode == TrainMode::EasyHints && app.currentOpener != nullptr && !app.holdUsed && !app.activeHasReachableTarget() && app.roundWinTimer <= 0.f) {
            drawText(win, app.fh, "Use Hold (" + Settings::scanName(app.settings.keys[ACT_HOLD]) + ") for this piece!",
                { centerX, lay.boardY - 18.f * sc }, static_cast<unsigned int>(16 * sc), sf::Color(255, 215, 110), true, true);
        }

        const float previewTile = std::floor(lay.tile * 0.68f);
        const float boxW = previewTile * 4.8f;
        const float leftX = lay.boardX - boxW - lay.tile * 0.8f;
        const float holdBottom = lay.boardY + previewTile * 3.2f + 16.f * sc;

        drawText(win, app.fh, "HOLD", { leftX, lay.boardY - 22.f * sc }, static_cast<unsigned int>(14 * sc), sf::Color(150, 160, 190));
        const float nextX = lay.boardX + BOARD_WIDTH * lay.tile + lay.tile * 0.8f;
        drawText(win, app.fh, "NEXT", { nextX, lay.boardY - 22.f * sc }, static_cast<unsigned int>(14 * sc), sf::Color(150, 160, 190));

        if (app.trainMode != TrainMode::FreeSandbox && app.currentOpener != nullptr) {
            drawText(win, app.fh, "Solved: " + std::to_string(app.completedRounds), { leftX, holdBottom },
                static_cast<unsigned int>(17 * sc), sf::Color::White);
            drawText(win, app.fh, "Streak: " + std::to_string(app.streak), { leftX, holdBottom + 24.f * sc },
                static_cast<unsigned int>(17 * sc), sf::Color(135, 230, 165));

            if (app.trainMode == TrainMode::EasyHints || app.roundWinTimer > 0.f) {
                drawText(win, app.fh, app.currentOpener->name, { leftX, holdBottom + 56.f * sc },
                    static_cast<unsigned int>(15 * sc), sf::Color(180, 200, 240));
            }
            else {
                drawText(win, app.fh, "Opener: ???", { leftX, holdBottom + 56.f * sc },
                    static_cast<unsigned int>(15 * sc), sf::Color(160, 165, 190));
            }

            if (app.activeOpeners.size() > 1) {
                drawText(win, app.fh, app.currentQueueExclusive ? "Queue: EXCLUSIVE" : "Queue: Overlap",
                    { leftX, holdBottom + 80.f * sc }, static_cast<unsigned int>(14 * sc),
                    app.currentQueueExclusive ? sf::Color(125, 225, 175) : sf::Color(225, 195, 105));
            }
        }

        float btnY = lay.boardY + VISIBLE_HEIGHT * lay.tile - 96.f * sc;
        hb.resetBtn = sf::FloatRect({ leftX, btnY }, { boxW, 40.f * sc });
        hb.menuBtn = sf::FloatRect({ leftX, btnY + 50.f * sc }, { boxW, 40.f * sc });

        drawButton(win, app.fh, hb.resetBtn, "Restart (" + Settings::scanName(app.settings.keys[ACT_RESET]) + ")", mousePos, static_cast<unsigned int>(14 * sc));
        drawButton(win, app.fh, hb.menuBtn, "Menu (Esc)", mousePos, static_cast<unsigned int>(14 * sc));

        return hb;
    }

} // namespace

namespace Game {

    sf::RenderWindow window(sf::VideoMode::getDesktopMode(), "Opener Helper", sf::State::Fullscreen);

    void Start() {
        window.setVerticalSyncEnabled(true);
        window.setKeyRepeatEnabled(false);

        AppState app;
        app.fh.init();
        app.settings.load();
        app.openers = OpenerStorage::loadAll(app.rng);

        sf::Clock clock;

        std::vector<std::pair<sf::FloatRect, int>> menuCheckboxes;
        std::vector<std::pair<sf::FloatRect, int>> menuDeletes;
        sf::FloatRect menuPrevPage, menuNextPage, menuAddOpener, menuSettingsBtn, menuExitBtn;
        std::array<sf::FloatRect, 4> menuModeBtns;
        SettingsHitboxes settingsHb;
        RecordHitboxes recordHb;
        TrainHitboxes trainHb;

        while (window.isOpen()) {
            float dt = clock.restart().asSeconds();
            sf::Vector2i mpI = sf::Mouse::getPosition(window);
            sf::Vector2f mousePos(static_cast<float>(mpI.x), static_cast<float>(mpI.y));

            if (app.feedbackTimer > 0.f) app.feedbackTimer = std::max(0.f, app.feedbackTimer - dt);
            if (app.borderFlashTimer > 0.f) app.borderFlashTimer = std::max(0.f, app.borderFlashTimer - dt);
            if (app.screen == AppScreen::Train && app.roundWinTimer > 0.f) {
                app.roundWinTimer -= dt;
                if (app.roundWinTimer <= 0.f) {
                    app.startNextRound();
                }
            }

            while (const std::optional<sf::Event> event = window.pollEvent()) {
                if (event->is<sf::Event::Closed>()) {
                    window.close();
                }
                else if (const auto* textEv = event->getIf<sf::Event::TextEntered>()) {
                    if (app.screen == AppScreen::Record && app.recEditingName) {
                        char32_t ch = textEv->unicode;
                        if (ch >= 32 && ch <= 126 && app.recName.size() < 26) {
                            app.recName.push_back(static_cast<char>(ch));
                        }
                    }
                }
                else if (const auto* mouseBtn = event->getIf<sf::Event::MouseButtonPressed>()) {
                    if (mouseBtn->button == sf::Mouse::Button::Left) {
                        sf::Vector2f clickPos(static_cast<float>(mouseBtn->position.x), static_cast<float>(mouseBtn->position.y));

                        if (app.screen == AppScreen::Menu) {
                            for (const auto& p : menuCheckboxes) {
                                if (p.first.contains(clickPos)) {
                                    app.openers[p.second].enabled = !app.openers[p.second].enabled;
                                    OpenerStorage::saveOne(app.openers[p.second]);
                                    break;
                                }
                            }
                            for (const auto& p : menuDeletes) {
                                if (p.first.contains(clickPos)) {
                                    OpenerStorage::deleteFile(app.openers[p.second]);
                                    app.openers.erase(app.openers.begin() + p.second);
                                    app.menuStatus = "Deleted opener file";
                                    break;
                                }
                            }
                            if (menuPrevPage.contains(clickPos) && app.menuPage > 0) --app.menuPage;
                            else if (menuNextPage.contains(clickPos)) ++app.menuPage;
                            else if (menuAddOpener.contains(clickPos)) app.startRecord();
                            else if (menuSettingsBtn.contains(clickPos)) {
                                app.screen = AppScreen::Settings;
                                app.rebindingAction = -1;
                            }
                            else if (menuExitBtn.contains(clickPos)) {
                                window.close();
                            }
                            else {
                                for (int m = 0; m < 4; ++m) {
                                    if (menuModeBtns[m].contains(clickPos)) {
                                        app.startTraining(static_cast<TrainMode>(m));
                                        break;
                                    }
                                }
                            }
                        }
                        else if (app.screen == AppScreen::Settings) {
                            bool handled = false;
                            const int deltas[4] = { -5, -1, +1, +5 };
                            for (int r = 0; r < 3; ++r) {
                                for (int b = 0; b < 4; ++b) {
                                    if (settingsHb.tuningBtns[r * 4 + b].contains(clickPos)) {
                                        if (r == 0) app.settings.dasMs += deltas[b];
                                        else if (r == 1) app.settings.arrMs += deltas[b];
                                        else app.settings.sdfMs += deltas[b];
                                        app.settings.clampValues();
                                        handled = true;
                                    }
                                }
                            }
                            if (!handled) {
                                for (int i = 0; i < ACT_COUNT; ++i) {
                                    if (settingsHb.keyBtns[i].contains(clickPos)) {
                                        app.rebindingAction = i;
                                        handled = true;
                                        break;
                                    }
                                }
                            }
                            if (!handled && settingsHb.defaultsBtn.contains(clickPos)) {
                                app.settings.resetDefaults();
                                app.rebindingAction = -1;
                            }
                            else if (!handled && settingsHb.backBtn.contains(clickPos)) {
                                app.settings.save();
                                app.rebindingAction = -1;
                                app.screen = AppScreen::Menu;
                                app.menuStatus = "Settings saved";
                            }
                        }
                        else if (app.screen == AppScreen::Record) {
                            app.recEditingName = recordHb.nameBox.contains(clickPos);
                            for (int t = 0; t < 7; ++t) {
                                if (recordHb.pieceBtns[t].contains(clickPos)) {
                                    app.recSelectPiece(t);
                                }
                            }
                            if (recordHb.undoBtn.contains(clickPos)) app.recUndo();
                            else if (recordHb.clearBtn.contains(clickPos)) app.startRecord();
                            else if (recordHb.saveBtn.contains(clickPos)) app.recSaveOpener();
                            else if (recordHb.backBtn.contains(clickPos)) app.screen = AppScreen::Menu;
                        }
                        else if (app.screen == AppScreen::Train) {
                            if (trainHb.resetBtn.contains(clickPos)) app.restartSameRound();
                            else if (trainHb.menuBtn.contains(clickPos)) app.screen = AppScreen::Menu;
                        }
                    }
                }
                else if (const auto* key = event->getIf<sf::Event::KeyPressed>()) {
                    if (app.screen == AppScreen::Menu) {
                        if (key->scancode == sf::Keyboard::Scan::Escape) {
                            window.close();
                        }
                    }
                    else if (app.screen == AppScreen::Settings) {
                        if (app.rebindingAction != -1) {
                            if (key->scancode != sf::Keyboard::Scan::Escape) {
                                app.settings.keys[app.rebindingAction] = key->scancode;
                            }
                            app.rebindingAction = -1;
                        }
                        else if (key->scancode == sf::Keyboard::Scan::Escape) {
                            app.settings.save();
                            app.screen = AppScreen::Menu;
                        }
                    }
                    else if (app.screen == AppScreen::Record) {
                        if (app.recEditingName) {
                            if (key->scancode == sf::Keyboard::Scan::Backspace && !app.recName.empty()) {
                                app.recName.pop_back();
                            }
                            else if (key->scancode == sf::Keyboard::Scan::Enter || key->scancode == sf::Keyboard::Scan::Escape) {
                                app.recEditingName = false;
                            }
                        }
                        else {
                            if (key->scancode == sf::Keyboard::Scan::Escape) {
                                app.screen = AppScreen::Menu;
                            }
                            else if (key->scancode >= sf::Keyboard::Scan::Num1 && key->scancode <= sf::Keyboard::Scan::Num7) {
                                int idx = static_cast<int>(key->scancode) - static_cast<int>(sf::Keyboard::Scan::Num1);
                                app.recSelectPiece(idx);
                            }
                            else {
                                for (int a = 0; a < ACT_COUNT; ++a) {
                                    if (key->scancode == app.settings.keys[a]) {
                                        app.handleGameplayAction(static_cast<GameAction>(a), true);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    else if (app.screen == AppScreen::Train) {
                        if (key->scancode == sf::Keyboard::Scan::Escape) {
                            app.screen = AppScreen::Menu;
                            app.clearInputTimers();
                        }
                        else {
                            for (int a = 0; a < ACT_COUNT; ++a) {
                                if (key->scancode == app.settings.keys[a]) {
                                    app.handleGameplayAction(static_cast<GameAction>(a), false);
                                    break;
                                }
                            }
                        }
                    }
                }
                else if (const auto* key = event->getIf<sf::Event::KeyReleased>()) {
                    if (app.screen == AppScreen::Record || app.screen == AppScreen::Train) {
                        if (key->scancode == app.settings.keys[ACT_LEFT] && app.moveDir == -1) {
                            app.moveDir = sf::Keyboard::isKeyPressed(app.settings.keys[ACT_RIGHT]) ? 1 : 0;
                            app.dasTimer = 0.f;
                            app.arrTimer = 0.f;
                        }
                        else if (key->scancode == app.settings.keys[ACT_RIGHT] && app.moveDir == 1) {
                            app.moveDir = sf::Keyboard::isKeyPressed(app.settings.keys[ACT_LEFT]) ? -1 : 0;
                            app.dasTimer = 0.f;
                            app.arrTimer = 0.f;
                        }
                    }
                }
            }

            if (app.screen == AppScreen::Record && !app.recEditingName) {
                app.stepMovement(dt, true);
            }
            else if (app.screen == AppScreen::Train && app.roundWinTimer <= 0.f) {
                app.stepMovement(dt, false);
            }

            window.clear(sf::Color(10, 11, 16));

            if (app.screen == AppScreen::Menu) {
                drawMenuScreen(app, window, mousePos, menuCheckboxes, menuDeletes,
                    menuPrevPage, menuNextPage, menuAddOpener, menuModeBtns, menuSettingsBtn, menuExitBtn);
            }
            else if (app.screen == AppScreen::Settings) {
                settingsHb = drawSettingsScreen(app, window, mousePos);
            }
            else if (app.screen == AppScreen::Record) {
                recordHb = drawRecordScreen(app, window, mousePos);
            }
            else if (app.screen == AppScreen::Train) {
                trainHb = drawTrainScreen(app, window, mousePos);
            }

            window.display();
        }
    }

} // namespace Game