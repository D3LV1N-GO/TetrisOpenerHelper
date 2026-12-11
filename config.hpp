#pragma once
#include <SFML/Graphics.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>

inline constexpr int BOARD_WIDTH = 10;
inline constexpr int VISIBLE_HEIGHT = 20;
inline constexpr int BUFFER_HEIGHT = 20;
inline constexpr int BOARD_HEIGHT = VISIBLE_HEIGHT + BUFFER_HEIGHT; // 40 строк

// Цвета для 7 фигур: I, O, T, S, Z, J, L
inline const std::array<sf::Color, 7> PIECE_COLORS = {
    sf::Color(0, 235, 240),   // I - Cyan
    sf::Color(240, 230, 0),   // O - Yellow
    sf::Color(170, 30, 240),  // T - Purple
    sf::Color(30, 230, 50),   // S - Green
    sf::Color(235, 35, 35),   // Z - Red
    sf::Color(40, 105, 245),  // J - Blue
    sf::Color(240, 155, 20)   // L - Orange
};

inline const std::array<std::string, 7> PIECE_NAMES = {
    "I", "O", "T", "S", "Z", "J", "L"
};

struct Layout {
    float tile;
    float boardX;
    float boardY;
    float uiScale;
};

inline Layout computeLayout(sf::Vector2u winSize) {
    float w = static_cast<float>(winSize.x);
    float h = static_cast<float>(winSize.y);

    float tile = std::floor(h * 0.76f / VISIBLE_HEIGHT);
    tile = std::clamp(tile, 16.f, 48.f);

    float boardW = BOARD_WIDTH * tile;
    float boardH = VISIBLE_HEIGHT * tile;

    return {
        tile,
        std::floor((w - boardW) * 0.5f),
        std::floor((h - boardH) * 0.5f),
        std::clamp(h / 900.f, 0.70f, 1.35f)
    };
}