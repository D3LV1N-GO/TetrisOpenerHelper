#include "includes.h"

void drawMiniPieceInBox(sf::RenderWindow& window, int pieceType, sf::Vector2f boxPos, sf::Vector2f boxSize, float tileSize, bool dimmed) {
    if (pieceType < 0 || pieceType >= 7) return;

    const Matrix& mat = PIECES[pieceType][0];
    int minX = 4, maxX = -1, minY = 4, maxY = -1;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (mat[r][c]) {
                minX = std::min(minX, c);
                maxX = std::max(maxX, c);
                minY = std::min(minY, r);
                maxY = std::max(maxY, r);
            }
        }
    }

    float pieceW = (maxX - minX + 1) * tileSize;
    float pieceH = (maxY - minY + 1) * tileSize;
    float startX = boxPos.x + (boxSize.x - pieceW) * 0.5f;
    float startY = boxPos.y + (boxSize.y - pieceH) * 0.5f;

    sf::Color color = dimmed ? sf::Color(110, 110, 120) : PIECE_COLORS[pieceType];

    sf::RectangleShape cell({ tileSize - 2.f, tileSize - 2.f });
    cell.setFillColor(color);

    for (int r = minY; r <= maxY; ++r) {
        for (int c = minX; c <= maxX; ++c) {
            if (!mat[r][c]) continue;
            cell.setPosition({
                startX + (c - minX) * tileSize + 1.f,
                startY + (r - minY) * tileSize + 1.f
            });
            window.draw(cell);
        }
    }
}

void Board::clear() {
    for (auto& row : grid) {
        row.fill(0);
    }
}

bool Board::canPlace(int pieceType, int rot, int px, int py) const {
    const Matrix& mat = PIECES[pieceType][rot];
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (mat[r][c] == 0) continue;
            int bx = px + c;
            int by = py + r;
            if (bx < 0 || bx >= BOARD_WIDTH || by < 0 || by >= BOARD_HEIGHT) {
                return false;
            }
            if (grid[by][bx] != 0) {
                return false;
            }
        }
    }
    return true;
}

void Board::lockPiece(const Tetromino& piece) {
    const Matrix& mat = PIECES[piece.type][piece.rot];
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (mat[r][c] == 0) continue;
            int bx = piece.x + c;
            int by = piece.y + r;
            if (bx >= 0 && bx < BOARD_WIDTH && by >= 0 && by < BOARD_HEIGHT) {
                grid[by][bx] = piece.type + 1;
            }
        }
    }
}

int Board::clearLines() {
    int writeRow = BOARD_HEIGHT - 1;
    int cleared = 0;

    for (int row = BOARD_HEIGHT - 1; row >= 0; --row) {
        bool full = true;
        for (int col = 0; col < BOARD_WIDTH; ++col) {
            if (grid[row][col] == 0) {
                full = false;
                break;
            }
        }
        if (full) {
            ++cleared;
        } else {
            if (writeRow != row) {
                grid[writeRow] = grid[row];
            }
            --writeRow;
        }
    }
    for (int row = writeRow; row >= 0; --row) {
        grid[row].fill(0);
    }
    return cleared;
}

int Board::getGhostY(const Tetromino& piece) const {
    int gy = piece.y;
    while (canPlace(piece.type, piece.rot, piece.x, gy + 1)) {
        ++gy;
    }
    return gy;
}

void Board::drawBoardAndBlocks(sf::RenderWindow& window, const Layout& lay, sf::Color borderColor) const {
    const float tile = lay.tile;
    const float ox = lay.boardX;
    const float oy = lay.boardY;

    sf::RectangleShape bg({ BOARD_WIDTH * tile, VISIBLE_HEIGHT * tile });
    bg.setPosition({ ox, oy });
    bg.setFillColor(sf::Color(15, 15, 22));
    window.draw(bg);

    sf::RectangleShape line({ BOARD_WIDTH * tile, 1.f });
    line.setFillColor(sf::Color(35, 35, 48));
    for (int i = 0; i <= VISIBLE_HEIGHT; ++i) {
        line.setPosition({ ox, oy + i * tile });
        window.draw(line);
    }

    line.setSize({ 1.f, VISIBLE_HEIGHT * tile });
    for (int i = 0; i <= BOARD_WIDTH; ++i) {
        line.setPosition({ ox + i * tile, oy });
        window.draw(line);
    }

    sf::RectangleShape cell({ tile - 2.f, tile - 2.f });
    for (int y = BUFFER_HEIGHT - 3; y < BOARD_HEIGHT; ++y) {
        for (int x = 0; x < BOARD_WIDTH; ++x) {
            int val = grid[y][x];
            if (val == 0) continue;
            cell.setFillColor(PIECE_COLORS[val - 1]);
            cell.setPosition({
                ox + x * tile + 1.f,
                oy + (y - BUFFER_HEIGHT) * tile + 1.f
            });
            window.draw(cell);
        }
    }

    sf::RectangleShape border({ BOARD_WIDTH * tile, VISIBLE_HEIGHT * tile });
    border.setPosition({ ox, oy });
    border.setFillColor(sf::Color::Transparent);
    border.setOutlineThickness(2.5f);
    border.setOutlineColor(borderColor);
    window.draw(border);
}

void Board::drawHints(sf::RenderWindow& window, const Layout& lay, const std::vector<OpenerStep>& steps, int currentPhase, int activeType) const {
    const float tile = lay.tile;
    const float ox = lay.boardX;
    const float oy = lay.boardY;

    sf::RectangleShape cell({ tile - 4.f, tile - 4.f });
    cell.setOutlineThickness(1.5f);

    for (const auto& st : steps) {
        if (st.phase != currentPhase) continue;
        bool isCurrent = (st.type == activeType);
        cell.setFillColor(isCurrent ? sf::Color(155, 155, 170, 125) : sf::Color(95, 95, 108, 100));
        cell.setOutlineColor(isCurrent ? sf::Color(230, 230, 245, 200) : sf::Color(150, 150, 165, 145));

        for (const auto& c : st.cells) {
            if (c.y < BUFFER_HEIGHT - 4) continue;
            cell.setPosition({
                ox + c.x * tile + 2.f,
                oy + (c.y - BUFFER_HEIGHT) * tile + 2.f
            });
            window.draw(cell);
        }
    }
}

void Board::drawActiveAndGhost(sf::RenderWindow& window, const Layout& lay, const Tetromino& active) const {
    const float tile = lay.tile;
    const float ox = lay.boardX;
    const float oy = lay.boardY;

    const Matrix& mat = PIECES[active.type][active.rot];
    const sf::Color baseColor = PIECE_COLORS[active.type];
    sf::RectangleShape cell({ tile - 2.f, tile - 2.f });

    // Ghost
    int ghostY = getGhostY(active);
    cell.setFillColor(sf::Color(baseColor.r, baseColor.g, baseColor.b, 65));
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!mat[r][c]) continue;
            int by = ghostY + r;
            if (by < BUFFER_HEIGHT - 4) continue;
            cell.setPosition({
                ox + (active.x + c) * tile + 1.f,
                oy + (by - BUFFER_HEIGHT) * tile + 1.f
            });
            window.draw(cell);
        }
    }

    // Active
    cell.setFillColor(baseColor);
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!mat[r][c]) continue;
            int by = active.y + r;
            cell.setPosition({
                ox + (active.x + c) * tile + 1.f,
                oy + (by - BUFFER_HEIGHT) * tile + 1.f
            });
            window.draw(cell);
        }
    }
}

void Board::drawHoldPanel(sf::RenderWindow& window, const Layout& lay, int holdType, bool holdUsed) const {
    const float previewTile = std::floor(lay.tile * 0.68f);
    const float boxW = previewTile * 4.8f;
    const float boxH = previewTile * 3.2f;

    sf::RectangleShape holdBox({ boxW, boxH });
    holdBox.setPosition({ lay.boardX - boxW - lay.tile * 0.8f, lay.boardY });
    holdBox.setFillColor(sf::Color(15, 15, 22));
    holdBox.setOutlineThickness(2.f);
    holdBox.setOutlineColor(sf::Color(90, 90, 115));
    window.draw(holdBox);

    drawMiniPieceInBox(window, holdType, holdBox.getPosition(), holdBox.getSize(), previewTile, holdUsed);
}

void Board::drawNextPanel(sf::RenderWindow& window, const Layout& lay, const std::deque<int>& queue) const {
    const float previewTile = std::floor(lay.tile * 0.68f);
    const float boxW = previewTile * 4.8f;
    const float nextX = lay.boardX + BOARD_WIDTH * lay.tile + lay.tile * 0.8f;
    const float nextSlotH = previewTile * 2.9f;
    const int nextCount = std::min(5, static_cast<int>(queue.size()));

    sf::RectangleShape nextBox({ boxW, nextSlotH * 5.f });
    nextBox.setPosition({ nextX, lay.boardY });
    nextBox.setFillColor(sf::Color(15, 15, 22));
    nextBox.setOutlineThickness(2.f);
    nextBox.setOutlineColor(sf::Color(90, 90, 115));
    window.draw(nextBox);

    for (int i = 0; i < nextCount; ++i) {
        drawMiniPieceInBox(window, queue[i], { nextX, lay.boardY + i * nextSlotH }, { boxW, nextSlotH }, previewTile, false);
    }
}