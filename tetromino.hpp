#pragma once

class Board;

class Tetromino {
public:
    int type = 0;
    int rot = 0;
    int x = 3;
    int y = 18;

    bool lastActionWasRotate = false;
    int lastKickIndex = 0;

    void spawn(int pieceType);
    bool move(int dx, int dy, const Board& board);
    bool rotate(int delta, const Board& board); // +1 CW, -1 CCW, 2 = 180°
};