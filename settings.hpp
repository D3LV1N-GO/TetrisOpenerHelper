#pragma once
#include <SFML/Window/Keyboard.hpp>
#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <string>

enum GameAction {
    ACT_LEFT = 0,
    ACT_RIGHT,
    ACT_SOFT_DROP,
    ACT_HARD_DROP,
    ACT_CW,
    ACT_CCW,
    ACT_180,
    ACT_HOLD,
    ACT_UNDO,
    ACT_RESET,
    ACT_COUNT
};

inline const std::array<std::string, ACT_COUNT> ACTION_LABELS = {
    "Move Left",
    "Move Right",
    "Soft Drop",
    "Hard Drop",
    "Rotate CW",
    "Rotate CCW",
    "Rotate 180",
    "Hold",
    "Undo",
    "Reset"
};

struct Settings {
    int dasMs = 133; // Delayed Auto Shift (ms)
    int arrMs = 0;   // Auto Repeat Rate (ms, 0 = instant)
    int sdfMs = 0;   // Soft Drop delay (ms, 0 = INF Sonic Drop)

    std::array<sf::Keyboard::Scan, ACT_COUNT> keys{};

    Settings() {
        resetDefaults();
    }

    void resetDefaults() {
        dasMs = 133;
        arrMs = 0;
        sdfMs = 0;

        keys[ACT_LEFT]      = sf::Keyboard::Scan::Left;
        keys[ACT_RIGHT]     = sf::Keyboard::Scan::Right;
        keys[ACT_SOFT_DROP] = sf::Keyboard::Scan::Down;
        keys[ACT_HARD_DROP] = sf::Keyboard::Scan::Space;
        keys[ACT_CW]        = sf::Keyboard::Scan::X;
        keys[ACT_CCW]       = sf::Keyboard::Scan::Z;
        keys[ACT_180]       = sf::Keyboard::Scan::A;
        keys[ACT_HOLD]      = sf::Keyboard::Scan::C;
        keys[ACT_UNDO]      = sf::Keyboard::Scan::Backspace;
        keys[ACT_RESET]     = sf::Keyboard::Scan::R;
    }

    float dasSec() const { return static_cast<float>(dasMs) / 1000.f; }
    float arrSec() const { return static_cast<float>(arrMs) / 1000.f; }
    float sdfSec() const { return static_cast<float>(sdfMs) / 1000.f; }

    void clampValues() {
        dasMs = std::clamp(dasMs, 0, 400);
        arrMs = std::clamp(arrMs, 0, 120);
        sdfMs = std::clamp(sdfMs, 0, 120);
    }

    void save(const std::string& path = "settings.cfg") const {
        std::ofstream out(path);
        if (!out) return;
        out << "dasMs " << dasMs << "\n";
        out << "arrMs " << arrMs << "\n";
        out << "sdfMs " << sdfMs << "\n";
        for (int i = 0; i < ACT_COUNT; ++i) {
            out << "key" << i << " " << static_cast<int>(keys[i]) << "\n";
        }
    }

    void load(const std::string& path = "settings.cfg") {
        std::ifstream in(path);
        if (!in) return;
        std::string k;
        int val = 0;
        while (in >> k >> val) {
            if (k == "dasMs") dasMs = val;
            else if (k == "arrMs") arrMs = val;
            else if (k == "sdfMs") sdfMs = val;
            else if (k.rfind("key", 0) == 0) {
                int idx = std::stoi(k.substr(3));
                if (idx >= 0 && idx < ACT_COUNT &&
                    val >= 0 && val < static_cast<int>(sf::Keyboard::ScancodeCount)) {
                    keys[idx] = static_cast<sf::Keyboard::Scan>(val);
                }
            }
        }
        clampValues();
    }

    static std::string scanName(sf::Keyboard::Scan scan) {
        using S = sf::Keyboard::Scan;
        switch (scan) {
        case S::Left:      return "Left";
        case S::Right:     return "Right";
        case S::Up:        return "Up";
        case S::Down:      return "Down";
        case S::Space:     return "Space";
        case S::Backspace: return "Backspace";
        case S::Enter:     return "Enter";
        case S::LShift:    return "LShift";
        case S::RShift:    return "RShift";
        case S::LControl:  return "LCtrl";
        case S::RControl:  return "RCtrl";
        case S::LAlt:      return "LAlt";
        case S::RAlt:      return "RAlt";
        case S::Tab:       return "Tab";
        default: break;
        }
        std::string desc = sf::Keyboard::getDescription(scan).toAnsiString();
        if (!desc.empty()) return desc;
        return "Key#" + std::to_string(static_cast<int>(scan));
    }
};