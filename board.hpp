#pragma once
#include <SFML/Graphics.hpp>
#include <array>
#include <deque>
#include <vector>
#include "config.hpp"

class Tetromino;
struct OpenerStep;

using Grid = std::array<std::array<int, BOARD_WIDTH>, BOARD_HEIGHT>;

class Board {
public:
    Grid grid{}; // 0 = пусто, 1..7 = цвет (pieceType + 1)

    void clear();
    bool canPlace(int pieceType, int rot, int px, int py) const;
    void lockPiece(const Tetromino& piece);
    int clearLines();
    int getGhostY(const Tetromino& piece) const;

    void drawBoardAndBlocks(sf::RenderWindow& window, const Layout& lay, sf::Color borderColor) const;
    void drawHints(sf::RenderWindow& window, const Layout& lay, const std::vector<OpenerStep>& steps, int currentPhase, int activeType) const;
    void drawActiveAndGhost(sf::RenderWindow& window, const Layout& lay, const Tetromino& active) const;
    void drawHoldPanel(sf::RenderWindow& window, const Layout& lay, int holdType, bool holdUsed) const;
    void drawNextPanel(sf::RenderWindow& window, const Layout& lay, const std::deque<int>& queue) const;
};

void drawMiniPieceInBox(sf::RenderWindow& window, int pieceType, sf::Vector2f boxPos, sf::Vector2f boxSize, float tileSize, bool dimmed = false);