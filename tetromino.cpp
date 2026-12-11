#include "includes.h"

void Tetromino::spawn(int pieceType) {
    type = pieceType;
    rot = 0;
    x = 3;
    y = BUFFER_HEIGHT - 2; // 18
    lastActionWasRotate = false;
    lastKickIndex = 0;
}

bool Tetromino::move(int dx, int dy, const Board& board) {
    if (board.canPlace(type, rot, x + dx, y + dy)) {
        x += dx;
        y += dy;
        lastActionWasRotate = false;
        return true;
    }
    return false;
}

bool Tetromino::rotate(int delta, const Board& board) {
    int toRot = (rot + delta + 4) % 4;
    bool is180 = (delta == 2 || delta == -2);

    const auto kicks = getKicks(type, rot, toRot, is180);
    for (int i = 0; i < static_cast<int>(kicks.size()); ++i) {
        int nx = x + kicks[i].x;
        int ny = y + kicks[i].y;
        if (board.canPlace(type, toRot, nx, ny)) {
            rot = toRot;
            x = nx;
            y = ny;
            lastActionWasRotate = true;
            lastKickIndex = i;
            return true;
        }
    }
    return false;
}