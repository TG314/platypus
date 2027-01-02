// platypus2.6: platypus2.4 with futility pruning, better quiescence and new evaluation terms
#include <string>
#include <utility>
#include <stdlib.h>
#include <iostream>
#include <vector>
#include <algorithm>
#include <tuple>
#include <sstream>
#include <future> 
#include <random>
#include <unordered_map>
long long nodes_searched = 0;

const std::uint64_t RANK_1 = 0xFF;
const std::uint64_t RANK_2 = 0xFF00;
const std::uint64_t RANK_3 = 0xFF0000;
const std::uint64_t RANK_4 = 0xFF000000;
const std::uint64_t RANK_5 = 0xFF00000000;
const std::uint64_t RANK_6 = 0xFF0000000000;
const std::uint64_t RANK_7 = 0xFF000000000000;
const std::uint64_t RANK_8 = 0xFF00000000000000;
const std::uint64_t FILE_A = 0x0101010101010101;
const std::uint64_t FILE_B = 0x0202020202020202;
const std::uint64_t FILE_C = 0x0404040404040404;
const std::uint64_t FILE_D = 0x0808080808080808;
const std::uint64_t FILE_E = 0x1010101010101010;
const std::uint64_t FILE_F = 0x2020202020202020;
const std::uint64_t FILE_G = 0x4040404040404040;
const std::uint64_t FILE_H = 0x8080808080808080;

std::uint64_t PASSED_PAWN_MASKS[64];

inline void init_passed_pawn_masks() {
    for (int sq = 0; sq < 64; ++sq) {
        const int file = sq % 8;
        std::uint64_t mask = FILE_A << file;
        if (file > 0) mask |= FILE_A << (file - 1);
        if (file < 7) mask |= FILE_A << (file + 1);
        PASSED_PAWN_MASKS[sq] = mask;
    }
}
const int MATE_SCORE = 100000;
const std::string FILES = "abcdefgh";
const std::uint16_t PIECE_VALUES[6] = {100, 320, 330, 500, 900, 0};
const int QUIESCENCE_MAX_DEPTH = 12;
int root_depth = 0;

const std::string SQUARES[64] = {
    "a1", "b1", "c1", "d1", "e1", "f1", "g1", "h1",
    "a2", "b2", "c2", "d2", "e2", "f2", "g2", "h2",
    "a3", "b3", "c3", "d3", "e3", "f3", "g3", "h3",
    "a4", "b4", "c4", "d4", "e4", "f4", "g4", "h4",
    "a5", "b5", "c5", "d5", "e5", "f5", "g5", "h5",
    "a6", "b6", "c6", "d6", "e6", "f6", "g6", "h6",
    "a7", "b7", "c7", "d7", "e7", "f7", "g7", "h7",
    "a8", "b8", "c8", "d8", "e8", "f8", "g8", "h8"
};

using namespace std;

// ---- PeSTO tapered evaluation: mg/eg material values, phase weights ----
const int MG_VALUE[6] = {82, 337, 365, 477, 1025, 0};   // P N B R Q K
const int EG_VALUE[6] = {94, 281, 297, 512,  936, 0};
const int PHASE_WEIGHT[6] = {0, 1, 1, 2, 4, 0};
const int TOTAL_PHASE = 24; // 4N*1 + 4B*1 + 4R*2 + 2Q*4

// ---- PeSTO / Rofchade piece-square tables ----
// Index 0 = a8 (top-left as conventionally printed). White looks up table[sq ^ 56],
// black looks up table[sq] directly (see pesto_lookup below) — this avoids having
// to hand-reorder every table into our own a1=0 square numbering.
const int16_t MG_PAWN_TABLE[64] = {
      0,   0,   0,   0,   0,   0,  0,   0,
     98, 134,  61,  95,  68, 126, 34, -11,
     -6,   7,  26,  31,  65,  56, 25, -20,
    -14,  13,   6,  21,  23,  12, 17, -23,
    -27,  -2,  -5,  12,  17,   6, 10, -25,
    -26,  -4,  -4, -10,   3,   3, 33, -12,
    -35,  -1, -20, -23, -15,  24, 38, -22,
      0,   0,   0,   0,   0,   0,  0,   0,
};
const int16_t EG_PAWN_TABLE[64] = {
      0,   0,   0,   0,   0,   0,   0,   0,
    178, 173, 158, 134, 147, 132, 165, 187,
     94, 100,  85,  67,  56,  53,  82,  84,
     32,  24,  13,   5,  -2,   4,  17,  17,
     13,   9,  -3,  -7,  -7,  -8,   3,  -1,
      4,   7,  -6,   1,   0,  -5,  -1,  -8,
     13,   8,   8,  10,  13,   0,   2,  -7,
      0,   0,   0,   0,   0,   0,   0,   0,
};
const int16_t MG_KNIGHT_TABLE[64] = {
    -167, -89, -34, -49,  61, -97, -15, -107,
     -73, -41,  72,  36,  23,  62,   7,  -17,
     -47,  60,  37,  65,  84, 129,  73,   44,
      -9,  17,  19,  53,  37,  69,  18,   22,
     -13,   4,  16,  13,  28,  19,  21,   -8,
     -23,  -9,  12,  10,  19,  17,  25,  -16,
     -29, -53, -12,  -3,  -1,  18, -14,  -19,
    -105, -21, -58, -33, -17, -28, -19,  -23,
};
const int16_t EG_KNIGHT_TABLE[64] = {
    -58, -38, -13, -28, -31, -27, -63, -99,
    -25,  -8, -25,  -2,  -9, -25, -24, -52,
    -24, -20,  10,   9,  -1,  -9, -19, -41,
    -17,   3,  22,  22,  22,  11,   8, -18,
    -18,  -6,  16,  25,  16,  17,   4, -18,
    -23,  -3,  -1,  15,  10,  -3, -20, -22,
    -42, -20, -10,  -5,  -2, -20, -23, -44,
    -29, -51, -23, -15, -22, -18, -50, -64,
};
const int16_t MG_BISHOP_TABLE[64] = {
    -29,   4, -82, -37, -25, -42,   7,  -8,
    -26,  16, -18, -13,  30,  59,  18, -47,
    -16,  37,  43,  40,  35,  50,  37,  -2,
     -4,   5,  19,  50,  37,  37,   7,  -2,
     -6,  13,  13,  26,  34,  12,  10,   4,
      0,  15,  15,  15,  14,  27,  18,  10,
      4,  15,  16,   0,   7,  21,  33,   1,
    -33,  -3, -14, -21, -13, -12, -39, -21,
};
const int16_t EG_BISHOP_TABLE[64] = {
    -14, -21, -11,  -8, -7,  -9, -17, -24,
     -8,  -4,   7, -12, -3, -13,  -4, -14,
      2,  -8,   0,  -1, -2,   6,   0,   4,
     -3,   9,  12,   9, 14,  10,   3,   2,
     -6,   3,  13,  19,  7,  10,  -3,  -9,
    -12,  -3,   8,  10, 13,   3,  -7, -15,
    -14, -18,  -7,  -1,  4,  -9, -15, -27,
    -23,  -9, -23,  -5, -9, -16,  -5, -17,
};
const int16_t MG_ROOK_TABLE[64] = {
     32,  42,  32,  51, 63,  9,  31,  43,
     27,  32,  58,  62, 80, 67,  26,  44,
     -5,  19,  26,  36, 17, 45,  61,  16,
    -24, -11,   7,  26, 24, 35,  -8, -20,
    -36, -26, -12,  -1,  9, -7,   6, -23,
    -45, -25, -16, -17,  3,  0,  -5, -33,
    -44, -16, -20,  -9, -1, 11,  -6, -71,
    -19, -13,   1,  17, 16,  7, -37, -26,
};
const int16_t EG_ROOK_TABLE[64] = {
    13, 10, 18, 15, 12,  12,   8,   5,
    11, 13, 13, 11, -3,   3,   8,   3,
     7,  7,  7,  5,  4,  -3,  -5,  -3,
     4,  3, 13,  1,  2,   1,  -1,   2,
     3,  5,  8,  4, -5,  -6,  -8, -11,
    -4,  0, -5, -1, -7, -12,  -8, -16,
    -6, -6,  0,  2, -9,  -9, -11,  -3,
    -9,  2,  3, -1, -5, -13,   4, -20,
};
const int16_t MG_QUEEN_TABLE[64] = {
    -28,   0,  29,  12,  59,  44,  43,  45,
    -24, -39,  -5,   1, -16,  57,  28,  54,
    -13, -17,   7,   8,  29,  56,  47,  57,
    -27, -27, -16, -16,  -1,  17,  -2,   1,
     -9, -26,  -9, -10,  -2,  -4,   3,  -3,
    -14,   2, -11,  -2,  -5,   2,  14,   5,
    -35,  -8,  11,   2,   8,  15,  -3,   1,
     -1, -18,  -9,  10, -15, -25, -31, -50,
};
const int16_t EG_QUEEN_TABLE[64] = {
     -9,  22,  22,  27,  27,  19,  10,  20,
    -17,  20,  32,  41,  58,  25,  30,   0,
    -20,   6,   9,  49,  47,  35,  19,   9,
      3,  22,  24,  45,  57,  40,  57,  36,
    -18,  28,  19,  47,  31,  34,  39,  23,
    -16, -27,  15,   6,   9,  17,  10,   5,
    -22, -23, -30, -16, -16, -23, -36, -32,
    -33, -28, -22, -43,  -5, -32, -20, -41,
};
const int16_t MG_KING_TABLE[64] = {
    -65,  23,  16, -15, -56, -34,   2,  13,
     29,  -1, -20,  -7,  -8,  -4, -38, -29,
     -9,  24,   2, -16, -20,   6,  22, -22,
    -17, -20, -12, -27, -30, -25, -14, -36,
    -49,  -1, -27, -39, -46, -44, -33, -51,
    -14, -14, -22, -46, -44, -30, -15, -27,
      1,   7,  -8, -64, -43, -16,   9,   8,
    -15,  36,  12, -54,   8, -28,  24,  14,
};
const int16_t EG_KING_TABLE[64] = {
    -74, -35, -18, -18, -11,  15,   4, -17,
    -12,  17,  14,  17,  17,  38,  23,  11,
     10,  17,  23,  15,  20,  45,  44,  13,
     -8,  22,  24,  27,  26,  33,  26,   3,
    -18,  -4,  21,  24,  27,  23,   9, -11,
    -19,  -3,  11,  21,  23,  16,   7,  -9,
    -27, -11,   4,  13,  14,   4,  -5, -17,
    -53, -34, -21, -11, -28, -14, -24, -43,
};

//zorbrist hashing 
std::uint64_t ZORBRIST_PIECE[12][64]; // 12 piece types (6 white, 6 black) x 64 squares
std::uint64_t ZORBRIST_SIDE;
std::uint64_t ZORBRIST_EN_PASSANT[64];
std::uint64_t ZORBRIST_CASTLE[4]; // 4 possible castle states (1 bit for each side)

void innit_zorbrist(){
    init_passed_pawn_masks();
    std::mt19937_64 rng(0); // fixed seed for reproducibility
    for (int piece = 0; piece < 12; piece++) {
        for (int sq = 0; sq < 64; sq++) {
            ZORBRIST_PIECE[piece][sq] = rng();
        }
    }
    ZORBRIST_SIDE = rng();
    for (int sq = 0; sq < 64; sq++) {
        ZORBRIST_EN_PASSANT[sq] = rng();
    }
    for (int i  = 0; i  <  4; i++)  ZORBRIST_CASTLE[i] = rng();
}


struct Move {
    int first, second;   // from, to
    bool operator==(const Move &o) const { return first == o.first && second == o.second; }
};

struct MoveList {
    Move moves[256];
    int count = 0;

    void push_back(const Move &m) { moves[count++] = m; }
    Move *begin() { return moves; }
    Move *end() { return moves + count; }
    const Move *begin() const { return moves; }
    const Move *end() const { return moves + count; }
    bool empty() const { return count == 0; }
    Move &operator[](int i) { return moves[i]; }
};

class Gamestate{
    public:
        bool castle[4] = {true, true, true, true}; // white kingside, white queenside, black kingside, black queenside
        int en_passant_target = -1; // -1 means no en passant target 
        int white_to_move = 1; // 1 if white to move, 0 if black to move
        bool wcastled = false;
        bool bcastled = false;
};

class Bitboard{
    public:
        std::uint64_t white_pawns = 0x000000000000FF00;
        std::uint64_t white_knights = 0x0000000000000042;
        std::uint64_t white_bishops = 0x0000000000000024;
        std::uint64_t white_rooks = 0x0000000000000081;
        std::uint64_t white_queens = 0x0000000000000008;
        std::uint64_t white_kings = 0x0000000000000010;

        std::uint64_t black_pawns = 0x00FF000000000000;
        std::uint64_t black_knights = 0x4200000000000000;
        std::uint64_t black_bishops = 0x2400000000000000;
        std::uint64_t black_rooks = 0x8100000000000000;
        std::uint64_t black_queens = 0x0800000000000000;
        std::uint64_t black_kings = 0x1000000000000000;

        std::uint64_t white_all = white_pawns | white_knights | white_bishops | white_rooks | white_queens | white_kings;
        std::uint64_t black_all = black_pawns | black_knights | black_bishops | black_rooks | black_queens | black_kings;
        std::uint64_t all_pieces = white_all | black_all;

        char piece_at(std::uint64_t sq)const{
            std::uint64_t bit = 1ULL << sq;
            if (white_pawns & bit) return 'P';
            if (white_knights & bit) return 'N';
            if (white_bishops & bit) return 'B';
            if (white_rooks & bit) return 'R';
            if (white_queens & bit) return 'Q';
            if (white_kings & bit) return 'K';
            if (black_pawns & bit) return 'p';
            if (black_knights & bit) return 'n';
            if (black_bishops & bit) return 'b';
            if (black_rooks & bit) return 'r';
            if (black_queens & bit) return 'q';
            if (black_kings & bit) return 'k';

            return ' ';
        } 
        std::uint64_t hash(const Gamestate &state) const{
            std::uint64_t h = 0;
            std::uint64_t boards[12] = {
                white_pawns,white_knights,white_bishops,white_rooks,white_queens,white_kings,
                black_pawns,black_knights,black_bishops,black_rooks,black_queens,black_kings
            };
            for (int piece = 0; piece < 12; piece++) {
                std::uint64_t b = boards[piece];
                while (b) {
                    int sq = __builtin_ctzll(b); // get index of least significant bit
                    h ^= ZORBRIST_PIECE[piece][sq]; // XOR with corresponding random number
                    b &= b - 1; // clear least significant bit
                }
            }
            if (!state.white_to_move) h^= ZORBRIST_SIDE;
            if (state.en_passant_target != -1)h^= ZORBRIST_EN_PASSANT[state.en_passant_target];
            for (int i = 0; i<4; i++) state.castle[i] ? h^= ZORBRIST_CASTLE[i] : 0;
            return h;
        }
};

enum TTFlag {TT_EXACT, TT_LOWERBOUND, TT_UPPERBOUND};

struct TTEntry {
    std::uint64_t hash = 0;
    int score  = 0;
    int depth = -1;
    TTFlag flag = TT_EXACT;
    int best_from = -1;
    int best_to = -1;
};

const int TT_SIZE = 1 << 22; 
TTEntry transposition_table[TT_SIZE];

std::vector<std::uint64_t> seen_positions;   // game so far, plus the line being searched

struct SeenGuard {
    SeenGuard(std::uint64_t h) { seen_positions.push_back(h); }
    ~SeenGuard() { seen_positions.pop_back(); }
};

inline void clear_tt() {
    seen_positions.clear();
    std::fill(std::begin(transposition_table), std::end(transposition_table), TTEntry());
}

inline TTEntry* tt_lookup(std::uint64_t h) {
    return &transposition_table[h & (TT_SIZE - 1)];
}

std::pair<char, std::int8_t> sq(std::uint8_t s[2]){
    int n = sizeof(FILES) / sizeof(FILES[0]);
    for (int idx = 0; idx < n; idx++){
        if (s[0] == FILES[idx]){
            return {FILES[idx], int(s[1]) - 1};
        }
    }
    return {' ', -1};
}

std::string sq_to_str(char pos[]) {
    if (pos == nullptr || pos[0] < 'a' || pos[0] > 'h' || pos[1] < '1' || pos[1] > '8') {
        return "";
    }

    const int file = pos[0] - 'a';
    const int rank = pos[1] - '1';
    return SQUARES[file + rank * 8];
}

int inbounds(int x, int y){
    return x >= 0 && x < 8 && y >= 0 && y < 8;
}
int piece_value(char piece){
    switch (piece) {
        case 'P': return PIECE_VALUES[0];
        case 'N': return PIECE_VALUES[1];
        case 'B': return PIECE_VALUES[2];
        case 'R': return PIECE_VALUES[3];
        case 'Q': return PIECE_VALUES[4];
        case 'K': return PIECE_VALUES[5];
        case 'p': return -PIECE_VALUES[0];
        case 'n': return -PIECE_VALUES[1];
        case 'b': return -PIECE_VALUES[2];
        case 'r': return -PIECE_VALUES[3];
        case 'q': return -PIECE_VALUES[4];
        case 'k': return -PIECE_VALUES[5];
        default: return 0;
    }
}
std::pair<int, int> sq_idx_to_xy(int idx){
    return {idx % 8, idx / 8};
}

int xy_to_sq_idx(int x, int y){
    return y * 8 + x;
}

void print_board(Bitboard &bb){
    cout << "\n   a b c d e f g h\n";
    for (int rank = 7; rank >= 0; rank--) {
        cout << rank + 1 << " ";
        for (int file = 0; file < 8; file++) {
            int idx = xy_to_sq_idx(file, rank);
            auto piece_info = bb.piece_at(idx);
            cout << "|";
            cout << piece_info;
        }
        cout << "| " << rank + 1 << "\n";
    }
    cout << "   a b c d e f g h\n";
}
int is_endgame(const Bitboard &bb) {
    std::uint64_t none_pawn_white = bb.white_all & ~bb.white_pawns;
    std::uint64_t none_pawn_black = bb.black_all & ~bb.black_pawns;
    int count = __builtin_popcountll(none_pawn_white) + __builtin_popcountll(none_pawn_black);
    return count <= 6; // Consider it endgame if there are 6 or fewer non-pawn pieces on the board
}

// ---- Magic bitboards for sliding pieces ----
struct Magic {
    std::uint64_t mask, magic;
    std::uint64_t *attacks;
    int shift;
    unsigned index(std::uint64_t occupied) const { return unsigned(((occupied & mask) * magic) >> shift); }
};
Magic ROOK_MAGICS[64], BISHOP_MAGICS[64];
std::uint64_t ROOK_TABLE_ATTACKS[102400], BISHOP_TABLE_ATTACKS[5248];

// square-by-square version, only used to fill the tables at start-up
std::uint64_t slow_attacks(int sq, std::uint64_t occupied, bool rook) {
    const int dirs[2][4][2] = {{{1,1},{1,-1},{-1,1},{-1,-1}}, {{1,0},{-1,0},{0,1},{0,-1}}};
    std::uint64_t result = 0;
    for (const auto &d : dirs[rook]) {
        for (int x = sq % 8 + d[0], y = sq / 8 + d[1]; x >= 0 && x < 8 && y >= 0 && y < 8; x += d[0], y += d[1]) {
            const std::uint64_t bit = 1ULL << (y * 8 + x);
            result |= bit;
            if (occupied & bit) break;
        }
    }
    return result;
}

void init_magics(Magic *magics, std::uint64_t *table, bool rook) {
    std::mt19937_64 rng(1);
    std::uint64_t occupancy[4096], reference[4096];
    int used[4096] = {}, attempt = 0;
    for (int sq = 0; sq < 64; sq++) {
        const std::uint64_t rank = 0xFFULL << (8 * (sq / 8)), file = 0x0101010101010101ULL << (sq % 8);
        // a piece on the far edge of a ray never changes the attack set
        const std::uint64_t edges = ((0xFFULL | 0xFF00000000000000ULL) & ~rank)
                                  | ((0x0101010101010101ULL | 0x8080808080808080ULL) & ~file);
        Magic &m = magics[sq];
        m.mask = slow_attacks(sq, 0, rook) & ~edges;
        m.shift = 64 - __builtin_popcountll(m.mask);
        m.attacks = table;

        int size = 0;
        std::uint64_t subset = 0;
        do {                                  // every possible set of blockers
            occupancy[size] = subset;
            reference[size] = slow_attacks(sq, subset, rook);
            size++;
            subset = (subset - m.mask) & m.mask;
        } while (subset);
        table += size;

        for (bool found = false; !found; ) {  // try random numbers until one has no harmful collisions
            m.magic = rng() & rng() & rng();
            attempt++;
            found = true;
            for (int i = 0; i < size; i++) {
                const unsigned idx = m.index(occupancy[i]);
                if (used[idx] != attempt) {
                    used[idx] = attempt;
                    m.attacks[idx] = reference[i];
                } else if (m.attacks[idx] != reference[i]) {
                    found = false;
                    break;
                }
            }
        }
    }
}

const bool MAGICS_READY = (init_magics(ROOK_MAGICS, ROOK_TABLE_ATTACKS, true),
                           init_magics(BISHOP_MAGICS, BISHOP_TABLE_ATTACKS, false), true);

inline std::uint64_t rook_attacks(int sq, std::uint64_t occupied) {
    return ROOK_MAGICS[sq].attacks[ROOK_MAGICS[sq].index(occupied)];
}
inline std::uint64_t bishop_attacks(int sq, std::uint64_t occupied) {
    return BISHOP_MAGICS[sq].attacks[BISHOP_MAGICS[sq].index(occupied)];
}

int is_white_attacked(int sq_idx, const Bitboard &bb) {
    std::uint64_t bit = 1ULL << sq_idx;

    // pawn attacks from black pawns
    if (((bb.black_pawns >> 7) & ~FILE_A) & bit) return true;
    if (((bb.black_pawns >> 9) & ~FILE_H) & bit) return true;

    // knight attacks (source pre-masked to avoid file wraparound)
    if (((bb.black_knights & ~FILE_A) >> 17) & bit) return true;
    if (((bb.black_knights & ~FILE_H) >> 15) & bit) return true;
    if (((bb.black_knights & ~(FILE_A | FILE_B)) >> 10) & bit) return true;
    if (((bb.black_knights & ~(FILE_G | FILE_H)) >> 6) & bit) return true;
    if (((bb.black_knights & ~FILE_H) << 17) & bit) return true;
    if (((bb.black_knights & ~FILE_A) << 15) & bit) return true;
    if (((bb.black_knights & ~(FILE_G | FILE_H)) << 10) & bit) return true;
    if (((bb.black_knights & ~(FILE_A | FILE_B)) << 6) & bit) return true;

    // black bishops / rooks / queens
    if (bishop_attacks(sq_idx, bb.all_pieces) & (bb.black_bishops | bb.black_queens)) return true;
    if (rook_attacks(sq_idx, bb.all_pieces) & (bb.black_rooks | bb.black_queens)) return true;

    // king attacks
    if ((bb.black_kings >> 8) & bit) return true;             // down (no wrap possible)
    if (((bb.black_kings >> 9) & ~FILE_H) & bit) return true; // down-left  (h-file wraps to a)
    if (((bb.black_kings >> 7) & ~FILE_A) & bit) return true; // down-right (a-file wraps to h)
    if (((bb.black_kings >> 1) & ~FILE_H) & bit) return true; // left       (a-file wraps to h)
    if ((bb.black_kings << 8) & bit) return true;             // up   (no wrap possible)
    if (((bb.black_kings << 9) & ~FILE_A) & bit) return true; // up-right   (h-file wraps to a)
    if (((bb.black_kings << 7) & ~FILE_H) & bit) return true; // up-left    (a-file wraps to h)
    if (((bb.black_kings << 1) & ~FILE_A) & bit) return true; // right      (h-file wraps to a)
    return false;
}

int is_black_attacked(int sq_idx, const Bitboard &bb) {
    std::uint64_t bit = 1ULL << sq_idx;

    //pawn attacks from white pawns
    if (((bb.white_pawns << 7) & ~FILE_H) & bit) return true;
    if (((bb.white_pawns << 9) & ~FILE_A) & bit) return true;

    // knight attacks
    if (((bb.white_knights & ~FILE_A) >> 17) & bit) return true;
    if (((bb.white_knights & ~FILE_H) >> 15) & bit) return true;
    if (((bb.white_knights & ~(FILE_A | FILE_B)) >> 10) & bit) return true;
    if (((bb.white_knights & ~(FILE_H | FILE_G)) >> 6) & bit) return true;
    if (((bb.white_knights & ~FILE_H) << 17) & bit) return true;
    if (((bb.white_knights & ~FILE_A) << 15) & bit) return true;
    if (((bb.white_knights & ~(FILE_G | FILE_H)) << 10) & bit) return true;
    if (((bb.white_knights & ~(FILE_A | FILE_B)) << 6) & bit) return true;


    // white bishops / rooks / queens
    if (bishop_attacks(sq_idx, bb.all_pieces) & (bb.white_bishops | bb.white_queens)) return true;
    if (rook_attacks(sq_idx, bb.all_pieces) & (bb.white_rooks | bb.white_queens)) return true;

    // king attacks
    if ((bb.white_kings >> 8) & bit) return true;             // down (no wrap possible)
    if (((bb.white_kings >> 9) & ~FILE_H) & bit) return true; // down-left  (h-file wraps to a)
    if (((bb.white_kings >> 7) & ~FILE_A) & bit) return true; // down-right (a-file wraps to h)
    if (((bb.white_kings >> 1) & ~FILE_H) & bit) return true; // left       (a-file wraps to h)
    if ((bb.white_kings << 8) & bit) return true;             // up   (no wrap possible)
    if (((bb.white_kings << 9) & ~FILE_A) & bit) return true; // up-right   (h-file wraps to a)
    if (((bb.white_kings << 7) & ~FILE_H) & bit) return true; // up-left    (a-file wraps to h)
    if (((bb.white_kings << 1) & ~FILE_A) & bit) return true; // right      (h-file wraps to a)
    return false;
}

int queen_development_pen(const Bitboard &bb) {
    int score = 0;
    int wundeveloped = 0;
    int wqueen_moved = 0;
    int bundeveloped = 0;
    int bqueen_moved = 0;
    
    wundeveloped += __builtin_popcountll(bb.white_knights & 0x42ULL);
    wundeveloped += __builtin_popcountll(bb.white_bishops & 0x24ULL);
    wqueen_moved = !(bb.white_queens & 0x8ULL);

    bundeveloped += __builtin_popcountll(bb.black_knights & 0x4200000000000000ULL);
    bundeveloped += __builtin_popcountll(bb.black_bishops & 0x2400000000000000ULL);
    bqueen_moved = !(bb.black_queens & 0x0800000000000000ULL);

    if (wqueen_moved && wundeveloped > 0) {
        score =  -20*wundeveloped;
    }
    if (bqueen_moved && bundeveloped > 0) {
        score += 20*bundeveloped;
    }
    return score;
}

int white_king_checked(const Bitboard &bb) {
    int king_sq = __builtin_ctzll(bb.white_kings);
    return is_white_attacked(king_sq, bb);
}
int black_king_checked(const Bitboard &bb) {
    int king_sq = __builtin_ctzll(bb.black_kings);
    return is_black_attacked(king_sq, bb);
}

MoveList generate_white_captures(const Bitboard &bb, const Gamestate &state) {
    MoveList moves;

    // Pawns — diagonal captures only, plus en passant
    std::uint64_t pawns = bb.white_pawns;
    while (pawns) {
        int sq_idx = __builtin_ctzll(pawns); pawns &= pawns - 1;
        int x = sq_idx % 8, y = sq_idx / 8;
        if (x > 0 && y < 7 && (bb.black_all & (1ULL << (sq_idx + 7))))
            moves.push_back({sq_idx, sq_idx + 7});
        if (x < 7 && y < 7 && (bb.black_all & (1ULL << (sq_idx + 9))))
            moves.push_back({sq_idx, sq_idx + 9});
        if (state.en_passant_target != -1) {
            if (x > 0 && y == 4 && sq_idx + 7 == state.en_passant_target)
                moves.push_back({sq_idx, sq_idx + 7});
            if (x < 7 && y == 4 && sq_idx + 9 == state.en_passant_target)
                moves.push_back({sq_idx, sq_idx + 9});
        }
    }

    // Knights
    const int knight_offsets[8][2] = {{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    std::uint64_t knights = bb.white_knights;
    while (knights) {
        int sq_idx = __builtin_ctzll(knights); knights &= knights - 1;
        int x = sq_idx % 8, y = sq_idx / 8;
        for (auto &off : knight_offsets) {
            int nx = x + off[0], ny = y + off[1];
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny * 8 + nx;
                if (bb.black_all & (1ULL << tsq)) moves.push_back({sq_idx, tsq});
            }
        }
    }

    // Bishops + queens (diagonals)
    std::uint64_t bishop_sliders = bb.white_bishops | bb.white_queens;
    while (bishop_sliders) {
        const int from = __builtin_ctzll(bishop_sliders); bishop_sliders &= bishop_sliders - 1;
        std::uint64_t targets = bishop_attacks(from, bb.all_pieces) & bb.black_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // Rooks + queens (orthogonals)
    std::uint64_t rook_sliders = bb.white_rooks | bb.white_queens;
    while (rook_sliders) {
        const int from = __builtin_ctzll(rook_sliders); rook_sliders &= rook_sliders - 1;
        std::uint64_t targets = rook_attacks(from, bb.all_pieces) & bb.black_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // King captures
    std::uint64_t kings = bb.white_kings;
    while (kings) {
        int sq_idx = __builtin_ctzll(kings); kings &= kings - 1;
        int x = sq_idx % 8, y = sq_idx / 8;
        for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) {
            if (!dx && !dy) continue;
            int nx = x+dx, ny = y+dy;
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny*8+nx;
                if (bb.black_all & (1ULL << tsq)) moves.push_back({sq_idx, tsq});
            }
        }
    }
    return moves;
}
MoveList generate_black_captures(const Bitboard &bb, const Gamestate &state) {
    MoveList moves;

    // Pawns — diagonal captures only, plus en passant
    std::uint64_t pawns = bb.black_pawns;
    while (pawns) {
        int sq_idx = __builtin_ctzll(pawns); pawns &= pawns - 1;
        int x = sq_idx % 8, y = sq_idx / 8;
        if (x > 0 && y > 0 && (bb.white_all & (1ULL << (sq_idx - 9))))
            moves.push_back({sq_idx, sq_idx - 9});
        if (x < 7 && y > 0 && (bb.white_all & (1ULL << (sq_idx - 7))))
            moves.push_back({sq_idx, sq_idx - 7});
        if (state.en_passant_target != -1) {
            if (x > 0 && y == 3 && sq_idx - 9 == state.en_passant_target)
                moves.push_back({sq_idx, sq_idx - 9});
            if (x < 7 && y == 3 && sq_idx - 7 == state.en_passant_target)
                moves.push_back({sq_idx, sq_idx - 7});
        }
    }

    // Knights
    const int knight_offsets[8][2] = {{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    std::uint64_t knights = bb.black_knights;
    while (knights) {
        int sq_idx = __builtin_ctzll(knights); knights &= knights - 1;
        int x = sq_idx % 8, y = sq_idx / 8;
        for (auto &off : knight_offsets) {
            int nx = x + off[0], ny = y + off[1];
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny * 8 + nx;
                if (bb.white_all & (1ULL << tsq)) moves.push_back({sq_idx, tsq});
            }
        }
    }

    // Bishops + queens (diagonals)
    std::uint64_t bishop_sliders = bb.black_bishops | bb.black_queens;
    while (bishop_sliders) {
        const int from = __builtin_ctzll(bishop_sliders); bishop_sliders &= bishop_sliders - 1;
        std::uint64_t targets = bishop_attacks(from, bb.all_pieces) & bb.white_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // Rooks + queens (orthogonals)
    std::uint64_t rook_sliders = bb.black_rooks | bb.black_queens;
    while (rook_sliders) {
        const int from = __builtin_ctzll(rook_sliders); rook_sliders &= rook_sliders - 1;
        std::uint64_t targets = rook_attacks(from, bb.all_pieces) & bb.white_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // King captures
    std::uint64_t kings = bb.black_kings;
    while (kings) {
        int sq_idx = __builtin_ctzll(kings); kings &= kings - 1;
        int x = sq_idx % 8, y = sq_idx / 8;
        for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) {
            if (!dx && !dy) continue;
            int nx = x+dx, ny = y+dy;
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny*8+nx;
                if (bb.white_all & (1ULL << tsq)) moves.push_back({sq_idx, tsq});
            }
        }
    }
    return moves;
}

MoveList generate_white_moves(const Bitboard &bb, const Gamestate &state) {
    MoveList moves;

    // Pawns
    uint64_t pawns = bb.white_pawns;
    while (pawns) {
        int sq = __builtin_ctzll(pawns); pawns &= pawns - 1;
        int x = sq % 8, y = sq / 8;
        if (y < 7) {
            int tsq = sq + 8;
            if (!(bb.all_pieces & (1ULL << tsq))) {
                moves.push_back({sq, tsq});
                if (y == 1) {
                    int tsq2 = sq + 16;
                    if (!(bb.all_pieces & (1ULL << tsq2)))
                        moves.push_back({sq, tsq2});
                }
            }
        }
        if (x > 0 && y < 7 && (bb.black_all & (1ULL << (sq + 7)))) moves.push_back({sq, sq + 7});
        if (x < 7 && y < 7 && (bb.black_all & (1ULL << (sq + 9)))) moves.push_back({sq, sq + 9});
        if (state.en_passant_target != -1) {
            if (x > 0 && y == 4 && sq + 7 == state.en_passant_target) moves.push_back({sq, sq + 7});
            if (x < 7 && y == 4 && sq + 9 == state.en_passant_target) moves.push_back({sq, sq + 9});
        }
    }

    // Knights
    const int knight_offsets[8][2] = {{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    uint64_t knights = bb.white_knights;
    while (knights) {
        int sq = __builtin_ctzll(knights); knights &= knights - 1;
        int x = sq % 8, y = sq / 8;
        for (auto &off : knight_offsets) {
            int nx = x + off[0], ny = y + off[1];
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny * 8 + nx;
                if (!(bb.white_all & (1ULL << tsq))) moves.push_back({sq, tsq});
            }
        }
    }

    // Bishops + queens (diagonals)
    std::uint64_t bishop_sliders = bb.white_bishops | bb.white_queens;
    while (bishop_sliders) {
        const int from = __builtin_ctzll(bishop_sliders); bishop_sliders &= bishop_sliders - 1;
        std::uint64_t targets = bishop_attacks(from, bb.all_pieces) & ~bb.white_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // Rooks + queens (orthogonals)
    std::uint64_t rook_sliders = bb.white_rooks | bb.white_queens;
    while (rook_sliders) {
        const int from = __builtin_ctzll(rook_sliders); rook_sliders &= rook_sliders - 1;
        std::uint64_t targets = rook_attacks(from, bb.all_pieces) & ~bb.white_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // King
    uint64_t kings = bb.white_kings;
    while (kings) {
        int sq = __builtin_ctzll(kings); kings &= kings - 1;
        int x = sq % 8, y = sq / 8;
        for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) {
            if (!dx && !dy) continue;
            int nx = x + dx, ny = y + dy;
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny * 8 + nx;
                if (!(bb.white_all & (1ULL << tsq))) moves.push_back({sq, tsq});
            }
        }
        if (state.castle[0] && !(bb.all_pieces & 0x60) && !is_white_attacked(sq, bb) && !is_white_attacked(sq+1, bb) && !is_white_attacked(sq+2, bb))
            moves.push_back({sq, sq + 2});
        if (state.castle[1] && !(bb.all_pieces & 0xE)  && !is_white_attacked(sq, bb) && !is_white_attacked(sq-1, bb) && !is_white_attacked(sq-2, bb))
            moves.push_back({sq, sq - 2});
    }

    return moves;
}
MoveList generate_black_moves(const Bitboard &bb, const Gamestate &state) {
    MoveList moves;

    // Pawns
    uint64_t pawns = bb.black_pawns;
    while (pawns) {
        int sq = __builtin_ctzll(pawns); pawns &= pawns - 1;
        int x = sq % 8, y = sq / 8;
        if (y > 0) {
            int tsq = sq - 8;
            if (!(bb.all_pieces & (1ULL << tsq))) {
                moves.push_back({sq, tsq});
                if (y == 6) {
                    int tsq2 = sq - 16;
                    if (!(bb.all_pieces & (1ULL << tsq2)))
                        moves.push_back({sq, tsq2});
                }
            }
        }
        if (x > 0 && y > 0 && (bb.white_all & (1ULL << (sq - 9)))) moves.push_back({sq, sq - 9});
        if (x < 7 && y > 0 && (bb.white_all & (1ULL << (sq - 7)))) moves.push_back({sq, sq - 7});
        if (state.en_passant_target != -1) {
            if (x > 0 && y == 3 && sq - 9 == state.en_passant_target) moves.push_back({sq, sq - 9});
            if (x < 7 && y == 3 && sq - 7 == state.en_passant_target) moves.push_back({sq, sq - 7});
        }
    }

    // Knights
    const int knight_offsets[8][2] = {{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
    uint64_t knights = bb.black_knights;
    while (knights) {
        int sq = __builtin_ctzll(knights); knights &= knights - 1;
        int x = sq % 8, y = sq / 8;
        for (auto &off : knight_offsets) {
            int nx = x + off[0], ny = y + off[1];
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny * 8 + nx;
                if (!(bb.black_all & (1ULL << tsq))) moves.push_back({sq, tsq});
            }
        }
    }

    // Bishops + queens (diagonals)
    std::uint64_t bishop_sliders = bb.black_bishops | bb.black_queens;
    while (bishop_sliders) {
        const int from = __builtin_ctzll(bishop_sliders); bishop_sliders &= bishop_sliders - 1;
        std::uint64_t targets = bishop_attacks(from, bb.all_pieces) & ~bb.black_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // Rooks + queens (orthogonals)
    std::uint64_t rook_sliders = bb.black_rooks | bb.black_queens;
    while (rook_sliders) {
        const int from = __builtin_ctzll(rook_sliders); rook_sliders &= rook_sliders - 1;
        std::uint64_t targets = rook_attacks(from, bb.all_pieces) & ~bb.black_all;
        while (targets) {
            moves.push_back({from, __builtin_ctzll(targets)});
            targets &= targets - 1;
        }
    }

    // King
    uint64_t kings = bb.black_kings;
    while (kings) {
        int sq = __builtin_ctzll(kings); kings &= kings - 1;
        int x = sq % 8, y = sq / 8;
        for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) {
            if (!dx && !dy) continue;
            int nx = x + dx, ny = y + dy;
            if (nx >= 0 && nx < 8 && ny >= 0 && ny < 8) {
                int tsq = ny * 8 + nx;
                if (!(bb.black_all & (1ULL << tsq))) moves.push_back({sq, tsq});
            }
        }
        if (state.castle[2] && !(bb.all_pieces & 0x6000000000000000) && !is_black_attacked(sq, bb) && !is_black_attacked(sq+1, bb) && !is_black_attacked(sq+2, bb))
            moves.push_back({sq, sq + 2});
        if (state.castle[3] && !(bb.all_pieces & 0xE00000000000000)  && !is_black_attacked(sq, bb) && !is_black_attacked(sq-1, bb) && !is_black_attacked(sq-2, bb))
            moves.push_back({sq, sq - 2});
    }

    return moves;
}



std::pair<Bitboard,Gamestate> make_white_move(const Bitboard &bb, const Gamestate &state, int from_sq, int to_sq) {
    Bitboard new_bb = bb;
    Gamestate new_state = state;

    std::uint64_t from_bit = 1ULL << from_sq;
    std::uint64_t to_bit = 1ULL << to_sq;

    int from_x = from_sq % 8;
    int from_y = from_sq / 8;
    int to_x = to_sq % 8;
    int to_y = to_sq / 8;

    // Determine which piece is moving
    if (bb.white_pawns & from_bit) {
        new_bb.white_pawns &= ~from_bit; // Remove pawn from original square
        new_bb.white_pawns |= to_bit; // Place pawn on target square
        if (state.en_passant_target != -1 && (to_bit == (1ULL << state.en_passant_target))) {
            // Handle en passant capture
            if (to_x > from_x) {
                new_bb.black_pawns &= ~(1ULL << (to_sq - 8)); // Capture pawn to the left
            } else {
                new_bb.black_pawns &= ~(1ULL << (to_sq - 8)); // Capture pawn to the right
            }
        }
        //promotion
        if (to_y == 7) {
            new_bb.white_pawns &= ~to_bit; // Remove pawn from promotion square
            new_bb.white_queens |= to_bit; // Promote to queen (for simplicity, always promote to queen)
        }
    } else if (bb.white_knights & from_bit) {
        new_bb.white_knights &= ~from_bit;
        new_bb.white_knights |= to_bit;
    } else if (bb.white_bishops & from_bit) {
        new_bb.white_bishops &= ~from_bit;
        new_bb.white_bishops |= to_bit;
    } else if (bb.white_rooks & from_bit) {
        new_bb.white_rooks &= ~from_bit;
        new_bb.white_rooks |= to_bit;
            if (from_x == 0 && from_y == 0) {
                new_state.castle[1] = false; 
            }else if (from_x == 7 && from_y == 0) {
                new_state.castle[0] = false;
            }

    } else if (bb.white_queens & from_bit) {
        new_bb.white_queens &= ~from_bit;
        new_bb.white_queens |= to_bit;
    } else if (bb.white_kings & from_bit) {
        new_bb.white_kings &= ~from_bit;
        new_bb.white_kings |= to_bit;
        // Handle castling
        if (from_x == 4 && from_y == 0) {
            if (to_x == 6 && to_y == 0) {
                // Kingside castling
                new_bb.white_rooks &= ~(1ULL << 7); // Remove rook from h1
                new_bb.white_rooks |= (1ULL << 5); // Place rook on f1
                new_state.wcastled = true;
            } else if (to_x == 2 && to_y == 0) {
                // Queenside castling
                new_bb.white_rooks &= ~(1ULL << 0); // Remove rook from a1
                new_bb.white_rooks |= (1ULL << 3); // Place rook on d1
                new_state.wcastled = true;
            }
        }
        new_state.castle[0] = false;
        new_state.castle[1] = false; 
    }

    // Handle captures
    if (bb.black_all & to_bit) {
        if (bb.black_pawns & to_bit) {
            new_bb.black_pawns &= ~to_bit; // Remove captured piece
        } else if (bb.black_knights & to_bit) {
            new_bb.black_knights &= ~to_bit;
        } else if (bb.black_bishops & to_bit) {
            new_bb.black_bishops &= ~to_bit;
        } else if (bb.black_rooks & to_bit) {
            new_bb.black_rooks &= ~to_bit;
            if (to_x == 0 && to_y == 7) {
                new_state.castle[3] = false; // If black rook is captured, black loses kingside castling rights
            }else if (to_x == 7 && to_y == 7) {
                new_state.castle[2] = false; // If black rook is captured, black loses queenside castling rights
            }
            
        } else if (bb.black_queens & to_bit) {
            new_bb.black_queens &= ~to_bit;
        }
    }
    new_state.white_to_move = !state.white_to_move;
    new_state.en_passant_target = -1; // Clear en passant target by default
    if (bb.white_pawns & from_bit) {
        if (to_y == from_y + 2) {
            new_state.en_passant_target = from_sq + 8; // Set en passant target square
        }
    }
    new_bb.white_all = new_bb.white_pawns | new_bb.white_knights | new_bb.white_bishops | new_bb.white_rooks | new_bb.white_queens | new_bb.white_kings;
    new_bb.black_all = new_bb.black_pawns | new_bb.black_knights | new_bb.black_bishops | new_bb.black_rooks | new_bb.black_queens | new_bb.black_kings;
    new_bb.all_pieces = new_bb.white_all | new_bb.black_all;
    return {new_bb, new_state}; 
}


std::pair<Bitboard,Gamestate> make_black_move(const Bitboard &bb, const Gamestate &state, int from_sq, int to_sq) {
    Bitboard new_bb = bb;
    Gamestate new_state = state;
    std::uint64_t from_bit = 1ULL << from_sq;
    std::uint64_t to_bit = 1ULL << to_sq;
    int from_x = from_sq % 8;
    int from_y = from_sq / 8;
    int to_x = to_sq % 8;
    int to_y = to_sq / 8;
    // Determine which piece is moving
    if (bb.black_pawns & from_bit) {
        new_bb.black_pawns &= ~from_bit; // Remove pawn from original square
        new_bb.black_pawns |= to_bit; // Place pawn on target square
        if (state.en_passant_target != -1 && (to_bit == (1ULL << state.en_passant_target))) {
            // Handle en passant capture
            if (to_x > from_x) {
                new_bb.white_pawns &= ~(1ULL << (to_sq + 8)); // Capture pawn to the left
            } else {
                new_bb.white_pawns &= ~(1ULL << (to_sq + 8)); // Capture pawn to the right
            }
        }
        //promotion
        if (to_y == 0) {
            new_bb.black_pawns &= ~to_bit; // Remove pawn from promotion square
            new_bb.black_queens |= to_bit; // Promote to queen (for simplicity, always promote to queen)
        }
    } else if (bb.black_knights & from_bit) {
        new_bb.black_knights &= ~from_bit;
        new_bb.black_knights |= to_bit;
    } else if (bb.black_bishops & from_bit) {
        new_bb.black_bishops &= ~from_bit;
        new_bb.black_bishops |= to_bit;
    } else if (bb.black_rooks & from_bit) {
        new_bb.black_rooks &= ~from_bit;
        new_bb.black_rooks |= to_bit;
            if (from_x == 0 && from_y == 7) {
                new_state.castle[3] = false; 
            }else if (from_x == 7 && from_y == 7) {
                new_state.castle[2] = false; 
            }
    } else if (bb.black_queens & from_bit) {
        new_bb.black_queens &= ~from_bit;
        new_bb.black_queens |= to_bit;
    } else if (bb.black_kings & from_bit) {
        new_bb.black_kings &= ~from_bit;
        new_bb.black_kings |= to_bit;
        // Handle castling
        if (from_x == 4 && from_y == 7) {
            if (to_x == 6 && to_y == 7) {
                // Kingside castling
                new_bb.black_rooks &= ~(1ULL << 63); // Remove rook from h8
                new_bb.black_rooks |= (1ULL << 61); // Place rook on f8
                new_state.bcastled = true;
            } else if (to_x == 2 && to_y == 7) {
                // Queenside castling
                new_bb.black_rooks &= ~(1ULL << 56); // Remove rook from a8
                new_bb.black_rooks |= (1ULL << 59); // Place rook on d8
                new_state.bcastled = true;
            }
        }  
        new_state.castle[2] = false; // Black loses kingside castling rights
        new_state.castle[3] = false; // Black loses queenside castling rights
    }
    // Handle captures
    if (bb.white_pawns & to_bit) {
        new_bb.white_pawns &= ~to_bit;
    } else if (bb.white_knights & to_bit) {
        new_bb.white_knights &= ~to_bit;
    } else if (bb.white_bishops & to_bit) {
        new_bb.white_bishops &= ~to_bit;
    } else if (bb.white_rooks & to_bit) {
        new_bb.white_rooks &= ~to_bit;
            if (to_x == 0 && to_y == 0) {
                    new_state.castle[1] = false; // If white rook is captured, white loses kingside castling rights
                }else if (to_x == 7 && to_y == 0) {
                    new_state.castle[0] = false; // If white rook is captured, white loses queenside castling rights
                }
    } else if (bb.white_queens & to_bit) {
        new_bb.white_queens &= ~to_bit;
    } else if (bb.white_kings & to_bit) {
        new_bb.white_kings &= ~to_bit;
    }
    new_state.white_to_move = !state.white_to_move;
    new_state.en_passant_target = -1; // Clear en passant target by default
    if (bb.black_pawns & from_bit) {
        if (to_y == from_y - 2) {
            new_state.en_passant_target = from_sq - 8; // Set en passant target square
        }
    }
    new_bb.white_all = new_bb.white_pawns | new_bb.white_knights | new_bb.white_bishops | new_bb.white_rooks | new_bb.white_queens | new_bb.white_kings;
    new_bb.black_all = new_bb.black_pawns | new_bb.black_knights | new_bb.black_bishops | new_bb.black_rooks | new_bb.black_queens | new_bb.black_kings;
    new_bb.all_pieces = new_bb.white_all | new_bb.black_all;

    //add to history for 3 move repetition detection
    //new_state.history.push_back(new_bb);

    return {new_bb, new_state}; 
}

bool is_passed_pawn(int sq_idx, const Bitboard &bb, bool white) {
    const int rank = sq_idx / 8;
    const std::uint64_t file_mask = PASSED_PAWN_MASKS[sq_idx];

    if (white) {
        const std::uint64_t ahead_mask = file_mask & ~((1ULL << ((rank + 1) * 8)) - 1);
        return !(bb.black_pawns & ahead_mask);
    } else {
        const std::uint64_t ahead_mask = file_mask & ((1ULL << (rank * 8)) - 1);
        return !(bb.white_pawns & ahead_mask);
    }
}

// index 0-5: P N B R Q K
inline int piece_type_index(char p) {
    switch (toupper(p)) {
        case 'P': return 0; case 'N': return 1; case 'B': return 2;
        case 'R': return 3; case 'Q': return 4; case 'K': return 5;
    }
    return -1;
}

inline int pesto_lookup(const int16_t table[64], int sq, bool white) {
    return white ? table[sq ^ 56] : table[sq];
}

int game_phase(const Bitboard &bb) {
    int phase = 0;
    phase += __builtin_popcountll(bb.white_knights | bb.black_knights) * PHASE_WEIGHT[1];
    phase += __builtin_popcountll(bb.white_bishops | bb.black_bishops) * PHASE_WEIGHT[2];
    phase += __builtin_popcountll(bb.white_rooks   | bb.black_rooks)   * PHASE_WEIGHT[3];
    phase += __builtin_popcountll(bb.white_queens  | bb.black_queens)  * PHASE_WEIGHT[4];
    return std::min(phase, TOTAL_PHASE); // clamp in case of promotions
}

int castling_evaluation(const Gamestate &state) {
    const int CASTLED = 40, RIGHT = 10;
    int score = 0;

    if (state.wcastled) score += CASTLED;
    else score += RIGHT * (state.castle[0] + state.castle[1]);

    if (state.bcastled) score -= CASTLED;
    else score -= RIGHT * (state.castle[2] + state.castle[3]);

    return score;
}
int mop_up(const Bitboard &bb) {
    bool white_wins = bb.black_all == bb.black_kings && (bb.white_rooks | bb.white_queens | bb.white_bishops);
    bool black_wins = bb.white_all == bb.white_kings && (bb.black_rooks | bb.black_queens | bb.black_bishops);
    if (white_wins == black_wins) return 0;
    int strong = __builtin_ctzll(white_wins ? bb.white_kings : bb.black_kings);
    int weak   = __builtin_ctzll(white_wins ? bb.black_kings : bb.white_kings);
    int file = weak % 8, rank = weak / 8;
    int from_centre = std::max(3 - file, file - 4) + std::max(3 - rank, rank - 4);
    int apart = abs(strong % 8 - file) + abs(strong / 8 - rank);
    int bonus = 40 * from_centre + 15 * (14 - apart);
    return white_wins ? bonus : -bonus;
}

// ---- bishop pair, rook files, mobility, king safety ----
inline std::uint64_t knight_targets(std::uint64_t b) {
    return ((b & ~FILE_H) << 17) | ((b & ~FILE_A) << 15) | ((b & ~(FILE_G | FILE_H)) << 10) | ((b & ~(FILE_A | FILE_B)) << 6)
         | ((b & ~FILE_A) >> 17) | ((b & ~FILE_H) >> 15) | ((b & ~(FILE_A | FILE_B)) >> 10) | ((b & ~(FILE_G | FILE_H)) >> 6);
}

// adds one side's terms to mg/eg (from that side's point of view)
void side_extras(const Bitboard &bb, bool white, int &mg, int &eg) {
    const std::uint64_t own      = white ? bb.white_all     : bb.black_all;
    const std::uint64_t pawns    = white ? bb.white_pawns   : bb.black_pawns;
    const std::uint64_t knights  = white ? bb.white_knights : bb.black_knights;
    const std::uint64_t bishops  = white ? bb.white_bishops : bb.black_bishops;
    const std::uint64_t rooks    = white ? bb.white_rooks   : bb.black_rooks;
    const std::uint64_t queens   = white ? bb.white_queens  : bb.black_queens;
    const std::uint64_t enemy_pawns = white ? bb.black_pawns : bb.white_pawns;
    const std::uint64_t enemy_king  = white ? bb.black_kings : bb.white_kings;
    const std::uint64_t enemy_pawn_attacks = white
        ? ((enemy_pawns & ~FILE_A) >> 9) | ((enemy_pawns & ~FILE_H) >> 7)
        : ((enemy_pawns & ~FILE_H) << 9) | ((enemy_pawns & ~FILE_A) << 7);
    const std::uint64_t safe = ~own & ~enemy_pawn_attacks;

    const std::uint64_t row = enemy_king | ((enemy_king & ~FILE_H) << 1) | ((enemy_king & ~FILE_A) >> 1);
    const std::uint64_t king_zone = row | (row << 8) | (row >> 8);
    int attackers = 0, units = 0;

    // mobility is counted relative to an average piece, so it does not change material values
    auto piece = [&](std::uint64_t targets, int average, int mg_weight, int eg_weight, int attack_weight) {
        const int n = __builtin_popcountll(targets & safe) - average;
        mg += n * mg_weight;
        eg += n * eg_weight;
        if (targets & king_zone) { attackers++; units += attack_weight; }
    };

    for (std::uint64_t b = knights; b; b &= b - 1)
        piece(knight_targets(b & (0 - b)), 4, 4, 4, 2);
    for (std::uint64_t b = bishops; b; b &= b - 1)
        piece(bishop_attacks(__builtin_ctzll(b), bb.all_pieces), 6, 4, 4, 2);
    for (std::uint64_t b = rooks; b; b &= b - 1) {
        const int sq = __builtin_ctzll(b);
        piece(rook_attacks(sq, bb.all_pieces), 7, 2, 3, 3);
        const std::uint64_t file = FILE_A << (sq % 8);
        if (!(pawns & file)) {
            const bool open = !(enemy_pawns & file);
            mg += open ? 25 : 12;
            eg += open ? 10 : 6;
        }
    }
    for (std::uint64_t b = queens; b; b &= b - 1) {
        const int sq = __builtin_ctzll(b);
        piece(bishop_attacks(sq, bb.all_pieces) | rook_attacks(sq, bb.all_pieces), 13, 1, 2, 5);
    }

    if (__builtin_popcountll(bishops) >= 2) { mg += 25; eg += 45; }

    // several pieces aimed at the enemy king are worth much more than one
    if (attackers >= 2) mg += std::min(units * units, 200);

    // pawn shield in front of a king that is still at the back
    const int king = __builtin_ctzll(white ? bb.white_kings : bb.black_kings);
    const int rank = white ? king / 8 : 7 - king / 8;
    if (rank <= 1) {
        for (int f = std::max(0, king % 8 - 1); f <= std::min(7, king % 8 + 1); f++) {
            const std::uint64_t file = FILE_A << f;
            const std::uint64_t near = white ? file & (0xFFFFULL << (8 * (king / 8 + 1)))
                                             : file & (0xFFFFULL << (8 * (king / 8 - 2)));
            if (pawns & near) mg += 10;
            else if (!(pawns & file)) mg -= 15;
        }
    }
}

int evaluate(const Bitboard &bb, bool endgame, const Gamestate &state) {
    (void)endgame;
    int mg_score = 0, eg_score = 0;
    auto accumulate = [&](std::uint64_t bits, int piece_idx,
                          const int16_t mg_table[64], const int16_t eg_table[64], bool white) {
        while (bits) {
            int sq = __builtin_ctzll(bits); bits &= bits - 1;
            int sign = white ? 1 : -1;
            mg_score += sign * (MG_VALUE[piece_idx] + pesto_lookup(mg_table, sq, white));
            eg_score += sign * (EG_VALUE[piece_idx] + pesto_lookup(eg_table, sq, white));
            if (piece_idx == 0 && is_passed_pawn(sq, bb, white)) {
                // by rank, counted from the pawn's own side
                static const int PASSED_MG[8] = {0, 5, 10, 15, 30, 55, 90, 0};
                static const int PASSED_EG[8] = {0, 15, 20, 35, 60, 100, 160, 0};
                const int r = white ? sq / 8 : 7 - sq / 8;
                mg_score += sign * PASSED_MG[r];
                eg_score += sign * PASSED_EG[r];
            }
        }
    };

    accumulate(bb.white_pawns,   0, MG_PAWN_TABLE,   EG_PAWN_TABLE,   true);
    accumulate(bb.white_knights, 1, MG_KNIGHT_TABLE, EG_KNIGHT_TABLE, true);
    accumulate(bb.white_bishops, 2, MG_BISHOP_TABLE, EG_BISHOP_TABLE, true);
    accumulate(bb.white_rooks,   3, MG_ROOK_TABLE,   EG_ROOK_TABLE,   true);
    accumulate(bb.white_queens,  4, MG_QUEEN_TABLE,  EG_QUEEN_TABLE,  true);
    accumulate(bb.white_kings,   5, MG_KING_TABLE,   EG_KING_TABLE,   true);

    accumulate(bb.black_pawns,   0, MG_PAWN_TABLE,   EG_PAWN_TABLE,   false);
    accumulate(bb.black_knights, 1, MG_KNIGHT_TABLE, EG_KNIGHT_TABLE, false);
    accumulate(bb.black_bishops, 2, MG_BISHOP_TABLE, EG_BISHOP_TABLE, false);
    accumulate(bb.black_rooks,   3, MG_ROOK_TABLE,   EG_ROOK_TABLE,   false);
    accumulate(bb.black_queens,  4, MG_QUEEN_TABLE,  EG_QUEEN_TABLE,  false);
    accumulate(bb.black_kings,   5, MG_KING_TABLE,   EG_KING_TABLE,   false);

    // doubled pawns: penalty for each extra pawn on a file
    for (int f = 0; f < 8; ++f) {
        const std::uint64_t file = FILE_A << f;
        const int extra = std::max(0, __builtin_popcountll(bb.white_pawns & file) - 1)
                        - std::max(0, __builtin_popcountll(bb.black_pawns & file) - 1);
        mg_score -= 10 * extra;
        eg_score -= 20 * extra;
    }

    int white_mg = 0, white_eg = 0, black_mg = 0, black_eg = 0;
    side_extras(bb, true, white_mg, white_eg);
    side_extras(bb, false, black_mg, black_eg);
    mg_score += white_mg - black_mg;
    eg_score += white_eg - black_eg;

    int phase = game_phase(bb);
    mg_score += castling_evaluation(state);
    int score = (mg_score * phase + eg_score * (TOTAL_PHASE - phase)) / TOTAL_PHASE;

    score += queen_development_pen(bb);
    score += mop_up(bb);
    return score;
}

bool has_legal_moves(const Bitboard &bb, const Gamestate &state, bool white) {
    auto moves = white ? generate_white_moves(bb, state) : generate_black_moves(bb, state);
    for (const auto &m : moves) {
        auto result = white ? make_white_move(bb, state, m.first, m.second)
                            : make_black_move(bb, state, m.first, m.second);
        bool in_check = white ? white_king_checked(result.first)
                              : black_king_checked(result.first);
        if (!in_check) return true;
    }
    return false;
}

int is_checkmate(const Bitboard &bb, const Gamestate &state) {
    bool white = state.white_to_move;
    bool in_check = white ? white_king_checked(bb) : black_king_checked(bb);
    if (!in_check) return false;
    return !has_legal_moves(bb, state, white);
}

int is_stalemate(const Bitboard &bb, const Gamestate &state) {
    bool white = state.white_to_move;
    bool in_check = white ? white_king_checked(bb) : black_king_checked(bb);
    if (in_check) return false;
    return !has_legal_moves(bb, state, white);
}

Move killers[64][2];          // quiet moves that caused a cutoff at this depth
int history_score[64][64];    // how often each quiet from/to has caused cutoffs

void record_cutoff(const Bitboard &bb, const Move &m, int depth) {
    if (bb.all_pieces & (1ULL << m.second)) return;   // captures are ordered already
    int d = std::min(depth, 63);
    if (!(killers[d][0] == m)) {
        killers[d][1] = killers[d][0];
        killers[d][0] = m;
    }
    int &h = history_score[m.first][m.second];
    h = std::min(h + depth * depth, 50000);
}

// Best first: hash move, then captures (MVV-LVA), then quiet moves
void order_moves(const Bitboard &bb, MoveList &list, int tt_from = -1, int tt_to = -1, int depth = 0) {
    int scores[256];
    for (int i = 0; i < list.count; i++) {
        Move m = list[i];
        char victim = bb.piece_at(m.second);
        int score = 0;
        if (m.first == tt_from && m.second == tt_to) score = 1000000;
        else if (victim != ' ')
            score = 100000 + 10 * abs(piece_value(victim)) - abs(piece_value(bb.piece_at(m.first)));
        else if (depth > 0 && m == killers[std::min(depth, 63)][0]) score = 90000;
        else if (depth > 0 && m == killers[std::min(depth, 63)][1]) score = 80000;
        else if (depth > 0) score = history_score[m.first][m.second];

        // insertion sort: no allocations, keeps equal moves in order
        int j = i - 1;
        while (j >= 0 && scores[j] < score) {
            scores[j + 1] = scores[j];
            list[j + 1] = list[j];
            j--;
        }
        scores[j + 1] = score;
        list[j + 1] = m;
    }
}

// ---- static exchange evaluation ----
const int SEE_VALUE[6] = {100, 320, 330, 500, 900, 20000};

inline std::uint64_t attackers_to(int sq, std::uint64_t occupied, const Bitboard &bb) {
    const std::uint64_t bit = 1ULL << sq;
    const std::uint64_t knight_zone =
          ((bit & ~FILE_H) << 17) | ((bit & ~FILE_A) << 15) | ((bit & ~(FILE_G | FILE_H)) << 10) | ((bit & ~(FILE_A | FILE_B)) << 6)
        | ((bit & ~FILE_A) >> 17) | ((bit & ~FILE_H) >> 15) | ((bit & ~(FILE_A | FILE_B)) >> 10) | ((bit & ~(FILE_G | FILE_H)) >> 6);
    const std::uint64_t row = bit | ((bit & ~FILE_H) << 1) | ((bit & ~FILE_A) >> 1);
    const std::uint64_t king_zone = (row | (row << 8) | (row >> 8)) & ~bit;
    const std::uint64_t white_pawn_from = ((bit & ~FILE_A) >> 9) | ((bit & ~FILE_H) >> 7);
    const std::uint64_t black_pawn_from = ((bit & ~FILE_H) << 9) | ((bit & ~FILE_A) << 7);
    return ((white_pawn_from & bb.white_pawns) | (black_pawn_from & bb.black_pawns)
          | (knight_zone & (bb.white_knights | bb.black_knights))
          | (king_zone & (bb.white_kings | bb.black_kings))
          | (bishop_attacks(sq, occupied) & (bb.white_bishops | bb.black_bishops | bb.white_queens | bb.black_queens))
          | (rook_attacks(sq, occupied) & (bb.white_rooks | bb.black_rooks | bb.white_queens | bb.black_queens))) & occupied;
}

inline int see_type(const Bitboard &bb, std::uint64_t bit) {
    if ((bb.white_pawns | bb.black_pawns) & bit) return 0;
    if ((bb.white_knights | bb.black_knights) & bit) return 1;
    if ((bb.white_bishops | bb.black_bishops) & bit) return 2;
    if ((bb.white_rooks | bb.black_rooks) & bit) return 3;
    if ((bb.white_queens | bb.black_queens) & bit) return 4;
    return 5;
}

// material the capturing side comes out with if both sides keep recapturing sensibly
int see(const Bitboard &bb, int from, int to, bool white) {
    std::uint64_t occupied = bb.all_pieces;
    int gain[32], d = 0;
    const std::uint64_t to_bit = 1ULL << to;
    if (occupied & to_bit) gain[0] = SEE_VALUE[see_type(bb, to_bit)];
    else {                                   // en passant
        gain[0] = SEE_VALUE[0];
        occupied ^= 1ULL << (white ? to - 8 : to + 8);
    }
    std::uint64_t from_bit = 1ULL << from;
    bool side = white;
    while (true) {
        const int piece = see_type(bb, from_bit);
        occupied ^= from_bit;
        side = !side;
        const std::uint64_t attackers = attackers_to(to, occupied, bb) & (side ? bb.white_all : bb.black_all);
        if (!attackers || d >= 31) break;
        // cheapest attacker recaptures
        const std::uint64_t groups[6] = {bb.white_pawns | bb.black_pawns, bb.white_knights | bb.black_knights,
            bb.white_bishops | bb.black_bishops, bb.white_rooks | bb.black_rooks,
            bb.white_queens | bb.black_queens, bb.white_kings | bb.black_kings};
        int next = 0;
        while (!(attackers & groups[next])) next++;
        // a king may not capture a defended piece
        if (next == 5 && (attackers_to(to, occupied, bb) & (side ? bb.black_all : bb.white_all))) break;
        d++;
        gain[d] = SEE_VALUE[piece] - gain[d - 1];
        from_bit = attackers & groups[next];
        from_bit &= 0 - from_bit;
    }
    while (d > 0) { gain[d - 1] = -std::max(-gain[d - 1], gain[d]); d--; }
    return gain[0];
}

int quiescence(const Bitboard &bb, const Gamestate &state, bool white, int alpha, int beta, int depth, int ply) {
    nodes_searched++;
    if (depth >= QUIESCENCE_MAX_DEPTH)
        return evaluate(bb, is_endgame(bb), state);

    bool in_check = white ? white_king_checked(bb) : black_king_checked(bb);

    int stand_pat = 0;
    if (!in_check) {
        stand_pat = evaluate(bb, is_endgame(bb), state);
        if (white) {
            if (stand_pat >= beta) return stand_pat;
            alpha = std::max(alpha, stand_pat);
        } else {
            if (stand_pat <= alpha) return stand_pat;
            beta = std::min(beta, stand_pat);
        }
    }

    auto moves = in_check
        ? (white ? generate_white_moves(bb, state)    : generate_black_moves(bb, state))
        : (white ? generate_white_captures(bb, state) : generate_black_captures(bb, state));

    order_moves(bb, moves);

    int legal_moves = 0;
    for (const auto &m : moves) {
        if (!in_check) {
            const std::uint64_t to_bit = 1ULL << m.second;
            const bool promotion = (m.second / 8 == 0 || m.second / 8 == 7)
                && ((bb.white_pawns | bb.black_pawns) & (1ULL << m.first));
            if (!promotion) {
                // delta pruning: even winning this piece could not reach the window
                const int best_gain = (bb.all_pieces & to_bit ? SEE_VALUE[see_type(bb, to_bit)] : SEE_VALUE[0]) + 200;
                if (!is_endgame(bb) && (white ? stand_pat + best_gain <= alpha : stand_pat - best_gain >= beta))
                    continue;
                // skip captures that lose material
                if (see(bb, m.first, m.second, white) < 0) continue;
            }
        }
        auto result = white ? make_white_move(bb, state, m.first, m.second)
                            : make_black_move(bb, state, m.first, m.second);
        if (white ? white_king_checked(result.first) : black_king_checked(result.first))
            continue;
        legal_moves++;

        int score = quiescence(result.first, result.second, !white, alpha, beta, depth + 1, ply + 1);
        if (white) {
            if (score >= beta) return score;
            alpha = std::max(alpha, score);
        } else {
            if (score <= alpha) return score;
            beta = std::min(beta, score);
        }
    }

    if (in_check && legal_moves == 0)
        return white ? -MATE_SCORE + ply : MATE_SCORE - ply;

    return white ? alpha : beta;
}


const int MATE_BOUND = MATE_SCORE - 1000;
int score_to_tt(int s, int ply)   { return s > MATE_BOUND ? s + ply : s < -MATE_BOUND ? s - ply : s; }
int score_from_tt(int s, int ply) { return s > MATE_BOUND ? s - ply : s < -MATE_BOUND ? s + ply : s; }

int minmax(const Bitboard &bb, const Gamestate &state, bool white, int depth, int alpha, int beta,int ply) {
    nodes_searched++;
    bool in_check = white ? white_king_checked(bb) : black_king_checked(bb);
    if (in_check && ply < 2 * root_depth)
        depth++;
    // --- TT PROBE ---
    std::uint64_t h = bb.hash(state);
    // a position that has already occurred counts as a draw
    if (std::find(seen_positions.begin(), seen_positions.end(), h) != seen_positions.end())
        return 0;
    TTEntry *entry = tt_lookup(h);
    if (entry->hash == h && entry->depth >= depth) {
        const int stored = score_from_tt(entry->score, ply);
        if      (entry->flag == TT_EXACT) return stored;
        else if (entry->flag == TT_LOWERBOUND) alpha = std::max(alpha, stored);
        else if (entry->flag == TT_UPPERBOUND) beta  = std::min(beta,  stored);
        if (alpha >= beta) return stored;
    }
    int tt_from  = -1;
    int tt_to    = -1;
    if (entry ->hash == h) {
        tt_from = entry->best_from;
        tt_to   = entry->best_to;
    }

    if (depth == 0) {
        int score = quiescence(bb, state, white, alpha, beta, 0, ply);
        entry->hash = h;
        entry->score = score_to_tt(score, ply);
        entry->depth = 0;
        entry->flag = score <= alpha ? TT_UPPERBOUND
            : score >= beta  ? TT_LOWERBOUND
            : TT_EXACT;
        return score;

    }

    // reverse futility pruning: near the leaves, a position already far outside
    // the window is very unlikely to come back inside it
    const std::uint64_t own_pieces = white ? bb.white_all & ~(bb.white_pawns | bb.white_kings)
                                           : bb.black_all & ~(bb.black_pawns | bb.black_kings);
    if (!in_check && depth <= 4 && own_pieces && std::abs(alpha) < MATE_BOUND && std::abs(beta) < MATE_BOUND) {
        const int margin = 120 * depth;
        const int static_score = evaluate(bb, is_endgame(bb), state);
        if (white && static_score - margin >= beta)  return static_score - margin;
        if (!white && static_score + margin <= alpha) return static_score + margin;
    }

    SeenGuard guard(h);
    int original_alpha = alpha;
    int original_beta = beta;
    int v;
    int best_from = -1;
    int best_to = -1;
    auto store_and_return = [&](int result) {
        if (entry->hash != h || depth >= entry->depth){
        TTFlag flag;
        if (result <= original_alpha) flag = TT_UPPERBOUND;
        else if (result >= original_beta) flag = TT_LOWERBOUND;
        else flag = TT_EXACT;

        entry->hash = h;
        entry->score = score_to_tt(result, ply);
        entry->depth = depth;
        entry->flag = flag;
        entry->best_from = best_from;
        entry->best_to = best_to;
        return result;
        }
        return result;
    };
    if (white) {
        v = -1000000;
        int old_v = v;
        int moves_searched = 0;
        if (!is_endgame(bb)){
            const int R = 2;
            bool in_check = white_king_checked(bb);
            if (depth >= 3 && !in_check) {
                Gamestate null_state = state;
                null_state.white_to_move = !white;
                null_state.en_passant_target = -1;
                int null_score = minmax(bb, null_state, !white, depth - 1 - R, beta - 1, beta,ply + 1);
                if (null_score >= beta){
                    if (entry->hash != h || depth >= entry->depth) {
                        entry->hash = h;
                        entry->score = score_to_tt(null_score, ply);
                        entry->depth = depth;
                        entry->flag = TT_LOWERBOUND;
                    }
                    return beta;
                }
            }
        }
        MoveList moves = generate_white_moves(bb, state);
        order_moves(bb, moves, tt_from, tt_to, depth);
        for (const auto &m : moves) {
                int from_sq = m.first;
                int to_sq   = m.second;
                auto result = make_white_move(bb, state, from_sq, to_sq);
                const Bitboard  &new_bb    = result.first;
                const Gamestate &new_state = result.second;
                if (white_king_checked(new_bb)) continue;
                moves_searched++;
                bool quiet = !(bb.all_pieces & (1ULL << to_sq));
                int score;
                //late move reductions: if its a quiet move dont search as deep
                if (depth >= 3 && moves_searched > 4 && quiet && !in_check && !black_king_checked(new_bb)) {
                    score = minmax(new_bb, new_state, false, depth-2, alpha, beta, ply + 1);
                    if (score > alpha) score = minmax(new_bb, new_state, false, depth-1, alpha, beta, ply + 1);
                } else score = minmax(new_bb, new_state, false, depth-1, alpha, beta, ply + 1);
                v = std::max(v, score);
                if (v>old_v) {
                    best_from = from_sq;
                    best_to = to_sq;
                    old_v = v;
                }
                alpha = std::max(alpha, v);
                if (beta <= alpha) { record_cutoff(bb, m, depth); break; }
            }

        if (moves_searched > 0) return store_and_return(v);
        return white_king_checked(bb) ? -MATE_SCORE + ply : 0;
    }else{
        v = 1000000;
        int old_v = v;
        int moves_searched = 0;
        if (!is_endgame(bb)){
            const int R = 2;
            bool in_check = black_king_checked(bb);
            if (depth >= 3 && !in_check) {
                Gamestate null_state = state;
                null_state.white_to_move = !white;
                null_state.en_passant_target = -1;
                int null_score = minmax(bb, null_state, !white, depth - 1 - R, alpha, alpha + 1, ply + 1);
                if (null_score <= alpha) {
                    if (entry->hash != h || depth >= entry->depth) {
                        entry->hash = h;
                        entry->score = score_to_tt(null_score, ply);
                        entry->depth = depth;
                        entry->flag = TT_UPPERBOUND;
                    }
                    return alpha;
                }
            }
        }
        MoveList moves = generate_black_moves(bb, state);
        order_moves(bb, moves, tt_from, tt_to, depth);
        for (const auto &m : moves) {
                int from_sq = m.first;
                int to_sq   = m.second;
                auto result = make_black_move(bb, state, from_sq, to_sq);
                const Bitboard  &new_bb    = result.first;
                const Gamestate &new_state = result.second;
                if (black_king_checked(new_bb)) continue;
                moves_searched++;
                bool quiet = !(bb.all_pieces & (1ULL << to_sq));
                int score;
                //late move reductions: if its a quiet move dont search as deep                
                if (depth >= 3 && moves_searched > 4 && quiet && !in_check && !white_king_checked(new_bb)) {
                    score = minmax(new_bb, new_state, true, depth-2, alpha, beta, ply + 1);
                    if (score < beta) score = minmax(new_bb, new_state, true, depth-1, alpha, beta, ply + 1);
                } else score = minmax(new_bb, new_state, true, depth-1, alpha, beta, ply + 1);
                v = std::min(v, score);
                if (v<old_v){
                    best_from = from_sq;
                    best_to = to_sq;
                    old_v = v;
                }
                beta = std::min(beta, v);
                if (beta <= alpha) { record_cutoff(bb, m, depth); break; }
            }

        if (moves_searched > 0) return store_and_return(v);
        return black_king_checked(bb) ? MATE_SCORE - ply : 0;
    }   
}


std::tuple<int,int,int> best_move(const Bitboard &bb, const Gamestate &state, bool white, int max_depth) {
    const int INF = 1000000;
    const int INITIAL_DELTA = 50;

    auto generate_legal = [&](bool side) {
        MoveList moves = side ? generate_white_moves(bb, state) 
                                                     : generate_black_moves(bb, state);
        moves.count = std::remove_if(moves.begin(), moves.end(), [&](const Move &move) {
            auto result = side ? make_white_move(bb, state, move.first, move.second)
                               : make_black_move(bb, state, move.first, move.second);
            return side ? white_king_checked(result.first) : black_king_checked(result.first);
        }) - moves.begin();
        return moves;
    };

    MoveList moves = generate_legal(white);
    if (moves.empty()) return {-1, -1, -1};

    // Against a lone king there are few pieces, so searching deeper is cheap
    if (bb.white_all == bb.white_kings || bb.black_all == bb.black_kings)
        max_depth = std::max(max_depth, 8);

    seen_positions.push_back(bb.hash(state));

    int best_from  = moves[0].first;
    int best_to    = moves[0].second;
    int best_score = white ? -INF : INF;
    int delta      = INITIAL_DELTA;

    for (int d = 1; d <= max_depth; ++d) {
        root_depth = d;
        // Place previous iteration's best move first for better cutoffs
        auto it = std::find(moves.begin(), moves.end(), Move{best_from, best_to});
        if (it != moves.end()) std::rotate(moves.begin(), it, it + 1);

        int alpha = -INF;
        int beta  = INF;
        if (d > 2) {
            alpha = best_score - delta;
            beta  = best_score + delta;
        }
 
        while (true) {
            const int window_alpha = alpha;
            const int window_beta  = beta;
            int iter_best_score = white ? -INF : INF;
            int iter_best_from  = best_from;
            int iter_best_to    = best_to;
            int search_alpha = window_alpha;
            int search_beta  = window_beta;

            for (const auto &m : moves) {
                int v;
                if (white) {
                    auto result = make_white_move(bb, state, m.first, m.second);
                    v = minmax(result.first, result.second, false, d - 1, search_alpha, search_beta, 1);
                    if (v > iter_best_score) {
                        iter_best_score = v;
                        iter_best_from  = m.first;
                        iter_best_to    = m.second;
                    }
                    if (v > search_alpha) search_alpha = v;
                    if (search_beta <= search_alpha) break;
                } else {
                    auto result = make_black_move(bb, state, m.first, m.second);
                    v = minmax(result.first, result.second, true, d - 1, search_alpha, search_beta, 1);
                    if (v < iter_best_score) {
                        iter_best_score = v;
                        iter_best_from  = m.first;
                        iter_best_to    = m.second;
                    }
                    if (v < search_beta) search_beta = v;
                    if (search_beta <= search_alpha) break;
                }
            }

            if (iter_best_score <= window_alpha) {
                // Fail-low: widen window downward and re-search
                alpha = window_alpha - delta;
                beta  = window_beta;
                delta *= 2;
            } else if (iter_best_score >= window_beta) {
                // Fail-high: widen window upward and re-search
                alpha = window_alpha;
                beta  = window_beta + delta;
                delta *= 2;
            } else {
                // Score within window — accept result
                best_score = iter_best_score;
                best_from  = iter_best_from;
                best_to    = iter_best_to;
                delta      = INITIAL_DELTA;
                break;
            }
        }
    }

    // remember where our move leads, so the next search knows it has happened
    auto played = white ? make_white_move(bb, state, best_from, best_to)
                        : make_black_move(bb, state, best_from, best_to);
    seen_positions.push_back(played.first.hash(played.second));

    return {best_score, best_from, best_to};
}
std::pair<Bitboard, Gamestate> engine_move(const Bitboard &bb, const Gamestate &state, bool white, int depth) {
    int from_sq, to_sq, score;
    std::tie(score, from_sq, to_sq) = best_move(bb, state, white, depth);
    if (from_sq == -1 || to_sq == -1) {
        std::cout << "No legal moves available" << std::endl;
        return {bb, state};
    }
    std::cout << "Best move: " << char('a' + (from_sq % 8)) << (from_sq / 8 + 1) << " to " << char('a' + (to_sq % 8)) << (to_sq / 8 + 1) << " with score " << score << std::endl;
    if (white) {
        return make_white_move(bb, state, from_sq, to_sq);
    } else {
        return make_black_move(bb, state,from_sq, to_sq);
    }
}       

void import_fen( Bitboard &bb, Gamestate &state) {
    clear_tt();
    std::string input_fen;
    std::cout << "Enter FEN string: ";
    std::getline(std::cin, input_fen);
    // 1. Reset all bitboards to 0 before parsing new state
    bb.white_pawns = bb.white_knights = bb.white_bishops = 0;
    bb.white_rooks = bb.white_queens = bb.white_kings = 0;
    bb.black_pawns = bb.black_knights = bb.black_bishops = 0;
    bb.black_rooks = bb.black_queens = bb.black_kings = 0;

    // 2. Split FEN into individual fields using stringstream
    std::stringstream ss(input_fen);
    std::string pieces, active_color, castling, en_passant;
    ss >> pieces >> active_color >> castling >> en_passant;

    // 3. Parse Piece Placement Field
    int rank = 7; // Start at rank 8 (index 7)
    int file = 0; // Start at file A (index 0)

    for (char c : pieces) {
        if (c == '/') {
            rank--;      // Move down to the next rank
            file = 0;    // Reset back to file A
        } 
        else if (std::isdigit(c)) {
            file += (c - '0'); // Skip empty squares
        } 
        else {
            // Determine square index (assuming 0 = a1, 63 = h8 layout)
            int square = rank * 8 + file;
            std::uint64_t bit = 1ULL << square;

            switch (c) {
                case 'P': bb.white_pawns |= bit; break;
                case 'N': bb.white_knights |= bit; break;
                case 'B': bb.white_bishops |= bit; break;
                case 'R': bb.white_rooks |= bit; break;
                case 'Q': bb.white_queens |= bit; break;
                case 'K': bb.white_kings |= bit; break;
                case 'p': bb.black_pawns |= bit; break;
                case 'n': bb.black_knights |= bit; break;
                case 'b': bb.black_bishops |= bit; break;
                case 'r': bb.black_rooks |= bit; break;
                case 'q': bb.black_queens |= bit; break;
                case 'k': bb.black_kings |= bit; break;
            }
            file++;
        }
    }

    // 4. Update the aggregate helper bitboards
    bb.white_all = bb.white_pawns | bb.white_knights | bb.white_bishops | 
                   bb.white_rooks | bb.white_queens | bb.white_kings;
    bb.black_all = bb.black_pawns | bb.black_knights | bb.black_bishops | 
                   bb.black_rooks | bb.black_queens | bb.black_kings;
    bb.all_pieces = bb.white_all | bb.black_all;

    // 5. Parse Active Color Field
    state.white_to_move = (active_color == "w");

    // 6. Parse Castling Rights Field
    state.castle[0] = (castling.find('K') != std::string::npos);
    state.castle[1] = (castling.find('Q') != std::string::npos);
    state.castle[2] = (castling.find('k') != std::string::npos);
    state.castle[3] = (castling.find('q') != std::string::npos);

    // 7. Parse En Passant Target Field
    if (en_passant == "-" || en_passant.length() < 2) {
        state.en_passant_target = -1;
    } else {
        int ep_file = en_passant[0] - 'a';
        int ep_rank = en_passant[1] - '1';
        state.en_passant_target = ep_rank * 8 + ep_file;
    }
}

int main() {
    innit_zorbrist();
    Bitboard bb;
    Gamestate state;
    cout << "Enter search depth (e.g., 4): ";
    int depth;
    cin >> depth;
    cin.ignore(); // Clear newline from input buffer
    cout <<"import FEN (I) or new game (N)? ";
    char choice;
    cin >> choice;
    cin.ignore(); // Clear newline from input buffer
    if (choice == 'I' || choice == 'i') {
        import_fen(bb, state);
        cout << "what is the castling rights (e.g., KQkq for all, - for none)? ";
        string castling_input;
        cin >> castling_input;
        state.castle[0] = (castling_input.find('K') != std::string::npos);
        state.castle[1] = (castling_input.find('Q') != std::string::npos);
        state.castle[2] = (castling_input.find('k') != std::string::npos);
        state.castle[3] = (castling_input.find('q') != std::string::npos);
    } else {
        clear_tt();
        bb = Bitboard();
        state = Gamestate();
    }
    cout << "what colour are you playing (W)hite or (B)lack? ";
    char player_choice;
    cin >> player_choice;
    cin.ignore(); // Clear newline from input buffer

    int player_colour = (player_choice == 'W' || player_choice == 'w') ? 1 : 0;
    
    while (true) {
        nodes_searched = 0;
        if (state.white_to_move == player_colour) {
            // Player's turn
            std::string move_input;
            std::cout << "Enter your move (e.g., e2e4): ";
            std::getline(std::cin, move_input);
            if (move_input.length() != 4) {
                std::cout << "Invalid move format. Please use the format e2e4." << std::endl;
                continue;
            }
            int from_file = move_input[0] - 'a';
            int from_rank = move_input[1] - '1';
            int to_file   = move_input[2] - 'a';
            int to_rank   = move_input[3] - '1';
            int from_sq = from_rank * 8 + from_file;
            int to_sq   = to_rank * 8 + to_file;
            auto result = state.white_to_move ? make_white_move(bb, state, from_sq, to_sq)
                                              : make_black_move(bb, state, from_sq, to_sq);
            bb = result.first;
            state = result.second;
        } else {
            std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            auto result = engine_move(bb, state, state.white_to_move, depth);
            bb = result.first;
            state = result.second;
            cout << nodes_searched << " nodes searched" << endl;
                std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
                auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
                std::cout << "Time taken: " << duration << " ms" << std::endl;
            float nps = nodes_searched / (duration / 1000.0);
            std::cout << "Nodes per second: " << nps << std::endl;
            print_board(bb);

        }
        
        if (is_checkmate(bb, state)) {
            std::cout << "Checkmate! " << (state.white_to_move ? "Black" : "White") << " wins!" << std::endl;
            break;
        } else if (is_stalemate(bb, state)) {
            std::cout << "Stalemate! It's a draw!" << std::endl;
            break;
        }
    }
    return 0;
}