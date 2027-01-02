// Platypus 2.5 - UCI chess engine
// Build: g++ -O3 -mpopcnt -static -std=c++17 -pthread platypus2.4.cpp -o platypus2.4.exe
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <exception>
#include <fstream>
#include <mutex>
#include <thread>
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
std::uint64_t nodes_searched = 0;

// ---- search control, shared between the input thread and the search thread ----
const int MAX_DEPTH = 64;
std::atomic<bool> stop_requested{false};
std::atomic<bool> pondering{false};
std::atomic<long long> search_start_ms{0};   // for the info lines
std::atomic<long long> clock_start_ms{0};    // for time limits (reset by ponderhit)
std::mutex wait_mutex;
std::condition_variable wait_cv;
// only touched by the search thread
long long hard_limit_ms = -1;
std::uint64_t node_limit = 0;
bool can_abort = false;
int seldepth = 0;
struct SearchAborted {};

long long now_ms();

// called once per node
inline void count_node(int ply) {
    nodes_searched++;
    if (ply > seldepth) seldepth = ply;
    if (!can_abort) return;
    if (node_limit && nodes_searched >= node_limit) throw SearchAborted{};
    if (nodes_searched & 1023) return;
    if (stop_requested) throw SearchAborted{};
    if (hard_limit_ms >= 0 && !pondering && now_ms() - clock_start_ms >= hard_limit_ms) throw SearchAborted{};
}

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
const std::uint16_t PIECE_VALUES[6] = {100, 320, 330, 500, 900, 0};
const int QUIESCENCE_MAX_DEPTH = 12;
int root_depth = 0;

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
    char promo = 0;      // 'q', 'r', 'b', 'n' (0 = none; the search always queens)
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

const int DEFAULT_HASH_MB = 128;
const int MAX_HASH_MB = 4096;
std::vector<TTEntry> transposition_table;

std::vector<std::uint64_t> seen_positions;   // game so far, plus the line being searched

struct SeenGuard {
    SeenGuard(std::uint64_t h) { seen_positions.push_back(h); }
    ~SeenGuard() { seen_positions.pop_back(); }
};

void clear_tt();   // defined after the killer and history tables

void resize_tt(int megabytes) {
    const std::size_t bytes = std::size_t(megabytes) * 1024 * 1024;
    std::size_t entries = 1;
    while (entries * 2 * sizeof(TTEntry) <= bytes) entries *= 2;
    transposition_table.clear();
    transposition_table.shrink_to_fit();
    transposition_table.resize(entries);
}

int hashfull() {   // permille, sampled
    const std::size_t sample = std::min<std::size_t>(1000, transposition_table.size());
    std::size_t used = 0;
    for (std::size_t i = 0; i < sample; i++) used += transposition_table[i].depth >= 0;
    return int(used * 1000 / sample);
}

inline TTEntry* tt_lookup(std::uint64_t h) {
    return &transposition_table[h & (transposition_table.size() - 1)];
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



// squares directly left and right of sq
inline std::uint64_t neighbours(int sq) {
    const std::uint64_t bit = 1ULL << sq;
    return ((bit << 1) & ~FILE_A) | ((bit >> 1) & ~FILE_H);
}

std::pair<Bitboard,Gamestate> make_white_move(const Bitboard &bb, const Gamestate &state, int from_sq, int to_sq, char promo = 0) {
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
            if (promo == 'r')      new_bb.white_rooks   |= to_bit;
            else if (promo == 'b') new_bb.white_bishops |= to_bit;
            else if (promo == 'n') new_bb.white_knights |= to_bit;
            else                   new_bb.white_queens  |= to_bit;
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
        if (to_y == from_y + 2 && (bb.black_pawns & neighbours(to_sq))) {
            new_state.en_passant_target = from_sq + 8; // Set en passant target square
        }
    }
    new_bb.white_all = new_bb.white_pawns | new_bb.white_knights | new_bb.white_bishops | new_bb.white_rooks | new_bb.white_queens | new_bb.white_kings;
    new_bb.black_all = new_bb.black_pawns | new_bb.black_knights | new_bb.black_bishops | new_bb.black_rooks | new_bb.black_queens | new_bb.black_kings;
    new_bb.all_pieces = new_bb.white_all | new_bb.black_all;
    return {new_bb, new_state}; 
}


std::pair<Bitboard,Gamestate> make_black_move(const Bitboard &bb, const Gamestate &state, int from_sq, int to_sq, char promo = 0) {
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
            if (promo == 'r')      new_bb.black_rooks   |= to_bit;
            else if (promo == 'b') new_bb.black_bishops |= to_bit;
            else if (promo == 'n') new_bb.black_knights |= to_bit;
            else                   new_bb.black_queens  |= to_bit;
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
        if (to_y == from_y - 2 && (bb.white_pawns & neighbours(to_sq))) {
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

void clear_tt() {
    seen_positions.clear();
    std::fill(transposition_table.begin(), transposition_table.end(), TTEntry());
    for (auto &k : killers) k[0] = k[1] = Move{0, 0};
    for (auto &row : history_score) for (int &h : row) h = 0;
}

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

int quiescence(const Bitboard &bb, const Gamestate &state, bool white, int alpha, int beta, int depth, int ply) {
    count_node(ply);
    if (depth >= QUIESCENCE_MAX_DEPTH)
        return evaluate(bb, is_endgame(bb), state);

    bool in_check = white ? white_king_checked(bb) : black_king_checked(bb);

    if (!in_check) {
        int stand_pat = evaluate(bb, is_endgame(bb), state);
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
    count_node(ply);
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
        if (entry->hash != h) entry->best_from = entry->best_to = -1;
        entry->hash = h;
        entry->score = score_to_tt(score, ply);
        entry->depth = 0;
        entry->flag = score <= alpha ? TT_UPPERBOUND
            : score >= beta  ? TT_LOWERBOUND
            : TT_EXACT;
        return score;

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
                        if (entry->hash != h) entry->best_from = entry->best_to = -1;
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
                        if (entry->hash != h) entry->best_from = entry->best_to = -1;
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


// ---- UCI front end and search driver ----

const char *ENGINE_NAME = "Platypus 2.5";
const char *ENGINE_AUTHOR = "arctiX";
const char *START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

struct Position {
    Bitboard bb;
    Gamestate state;
};

struct Limits {
    int depth = MAX_DEPTH;
    std::uint64_t nodes = 0;               // 0 = no limit
    int mate = 0;                          // stop once a mate in this many moves is found
    long long soft_ms = -1, hard_ms = -1;  // -1 = no time limit
    bool infinite = false;
    std::vector<std::string> searchmoves;
};

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::mutex output_mutex;

// Build with -DPLATYPUS_LOG to record the conversation with the GUI in platypus_log.txt
std::string log_path = "platypus_log.txt";   // main() puts it in the program's own folder
void log_line(const char *direction, const std::string &line) {
#ifdef PLATYPUS_LOG
    static std::mutex log_mutex;
    static std::ofstream file(log_path, std::ios::app);
    static const long long started = now_ms();
    std::lock_guard<std::mutex> lock(log_mutex);
    file << now_ms() - started << " ms " << direction << ' ' << line << std::endl;
#else
    (void)direction;
    (void)line;
#endif
}

#ifdef PLATYPUS_LOG
void log_crash(int sig) {
    log_line("CRASH", "signal " + std::to_string(sig));
    std::_Exit(3);
}
void log_terminate() {
    log_line("CRASH", "unhandled C++ exception");
    std::_Exit(3);
}
#endif

void say(const std::string &line) {
    std::lock_guard<std::mutex> lock(output_mutex);
    log_line("sent", line);
    std::cout << line << std::endl;
}

Position apply_move(const Position &p, const Move &m) {
    auto r = p.state.white_to_move ? make_white_move(p.bb, p.state, m.first, m.second, m.promo)
                                   : make_black_move(p.bb, p.state, m.first, m.second, m.promo);
    return {r.first, r.second};
}

std::vector<Move> legal_moves(const Position &p, bool underpromotions) {
    const bool white = p.state.white_to_move;
    MoveList pseudo = white ? generate_white_moves(p.bb, p.state) : generate_black_moves(p.bb, p.state);
    const std::uint64_t pawns = white ? p.bb.white_pawns : p.bb.black_pawns;
    std::vector<Move> out;
    for (Move m : pseudo) {
        const Position next = apply_move(p, m);
        if (white ? white_king_checked(next.bb) : black_king_checked(next.bb)) continue;
        const bool promotes = (pawns & (1ULL << m.first)) && (m.second / 8 == 0 || m.second / 8 == 7);
        if (!promotes) { out.push_back(m); continue; }
        for (char piece : {'q', 'r', 'b', 'n'}) {
            m.promo = piece;
            out.push_back(m);
            if (!underpromotions) break;
        }
    }
    return out;
}

std::string move_to_uci(const Move &m) {
    std::string s;
    s += char('a' + m.first % 8);
    s += char('1' + m.first / 8);
    s += char('a' + m.second % 8);
    s += char('1' + m.second / 8);
    if (m.promo) s += m.promo;
    return s;
}

bool find_move(const Position &p, const std::string &text, Move &out) {
    for (const Move &m : legal_moves(p, true)) {
        if (move_to_uci(m) == text) { out = m; return true; }
    }
    return false;
}

// Returns false (leaving p untouched) if the FEN cannot be used
bool parse_fen(const std::string &fen, Position &p) {
    std::stringstream ss(fen);
    std::string pieces, colour, castling = "-", en_passant = "-";
    if (!(ss >> pieces >> colour)) return false;
    ss >> castling >> en_passant;
    if (colour != "w" && colour != "b") return false;

    Position n;
    std::uint64_t boards[12] = {};
    const std::string letters = "PNBRQKpnbrqk";
    int rank = 7, file = 0;
    for (char c : pieces) {
        if (c == '/') {
            if (file != 8) return false;
            rank--;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
        } else {
            const auto piece = letters.find(c);
            if (piece == std::string::npos || file > 7 || rank < 0) return false;
            boards[piece] |= 1ULL << (rank * 8 + file);
            file++;
        }
        if (file > 8) return false;
    }
    if (rank != 0 || file != 8) return false;
    if (__builtin_popcountll(boards[5]) != 1 || __builtin_popcountll(boards[11]) != 1) return false;
    if ((boards[0] | boards[6]) & (RANK_1 | RANK_8)) return false;

    Bitboard &bb = n.bb;
    bb.white_pawns = boards[0]; bb.white_knights = boards[1]; bb.white_bishops = boards[2];
    bb.white_rooks = boards[3]; bb.white_queens  = boards[4]; bb.white_kings   = boards[5];
    bb.black_pawns = boards[6]; bb.black_knights = boards[7]; bb.black_bishops = boards[8];
    bb.black_rooks = boards[9]; bb.black_queens  = boards[10]; bb.black_kings  = boards[11];
    bb.white_all = boards[0] | boards[1] | boards[2] | boards[3] | boards[4] | boards[5];
    bb.black_all = boards[6] | boards[7] | boards[8] | boards[9] | boards[10] | boards[11];
    bb.all_pieces = bb.white_all | bb.black_all;

    Gamestate &state = n.state;
    state.white_to_move = (colour == "w");
    // a castling right only counts if the king and rook are still at home
    const bool wk = bb.white_kings & (1ULL << 4), bk = bb.black_kings & (1ULL << 60);
    state.castle[0] = wk && (bb.white_rooks & (1ULL << 7))  && castling.find('K') != std::string::npos;
    state.castle[1] = wk && (bb.white_rooks & (1ULL << 0))  && castling.find('Q') != std::string::npos;
    state.castle[2] = bk && (bb.black_rooks & (1ULL << 63)) && castling.find('k') != std::string::npos;
    state.castle[3] = bk && (bb.black_rooks & (1ULL << 56)) && castling.find('q') != std::string::npos;

    state.en_passant_target = -1;
    const char ep_rank = state.white_to_move ? '6' : '3';
    if (en_passant.size() == 2 && en_passant[0] >= 'a' && en_passant[0] <= 'h' && en_passant[1] == ep_rank) {
        const int target = (en_passant[1] - '1') * 8 + (en_passant[0] - 'a');
        // same rule as make_move: keep it only if a pawn could actually capture there
        const int pawn_sq = state.white_to_move ? target - 8 : target + 8;
        const std::uint64_t victim = state.white_to_move ? bb.black_pawns : bb.white_pawns;
        const std::uint64_t takers = state.white_to_move ? bb.white_pawns : bb.black_pawns;
        if ((victim & (1ULL << pawn_sq)) && (takers & neighbours(pawn_sq))) state.en_passant_target = target;
    }

    // the side that has just moved must not be in check
    if (state.white_to_move ? black_king_checked(bb) : white_king_checked(bb)) return false;
    p = n;
    return true;
}

std::string score_to_uci(int score) {   // score from the side to move's point of view
    if (score > MATE_BOUND)  return "mate " + std::to_string((MATE_SCORE - score + 1) / 2);
    if (score < -MATE_BOUND) return "mate -" + std::to_string((MATE_SCORE + score + 1) / 2);
    return "cp " + std::to_string(score);
}

// Follow the hash moves from the position after `first`
std::vector<Move> extract_pv(const Position &root, const Move &first, int max_length) {
    std::vector<Move> pv = {first};
    Position p = apply_move(root, first);
    std::vector<std::uint64_t> visited = {root.bb.hash(root.state)};
    while ((int)pv.size() < max_length) {
        const std::uint64_t h = p.bb.hash(p.state);
        if (std::find(visited.begin(), visited.end(), h) != visited.end()) break;
        visited.push_back(h);
        const TTEntry *entry = tt_lookup(h);
        if (entry->hash != h || entry->best_from < 0) break;
        bool found = false;
        for (const Move &m : legal_moves(p, false)) {
            if (m.first == entry->best_from && m.second == entry->best_to) {
                pv.push_back(m);
                p = apply_move(p, m);
                found = true;
                break;
            }
        }
        if (!found) break;
    }
    return pv;
}

void report(int depth, int score, const char *bound, const std::vector<Move> &pv) {
    const long long elapsed = now_ms() - search_start_ms;
    std::string line = "info depth " + std::to_string(depth)
        + " seldepth " + std::to_string(std::max(depth, seldepth))
        + " score " + score_to_uci(score) + bound
        + " nodes " + std::to_string(nodes_searched)
        + " nps " + std::to_string(nodes_searched * 1000 / std::max(1LL, elapsed))
        + " hashfull " + std::to_string(hashfull())
        + " time " + std::to_string(elapsed)
        + " pv";
    for (const Move &m : pv) line += " " + move_to_uci(m);
    say(line);
}

// Iterative deepening with aspiration windows. Runs on the search thread.
void run_search(Position root, std::vector<std::uint64_t> history, Limits limits) {
    const int INF = 1000000;
    const int INITIAL_DELTA = 50;
    const bool white = root.state.white_to_move;
    const int sign = white ? 1 : -1;

    log_line("info", "search thread started");
    nodes_searched = 0;
    seldepth = 0;
    node_limit = limits.nodes;
    hard_limit_ms = limits.hard_ms;
    can_abort = false;

    std::vector<Move> moves = legal_moves(root, false);
    if (!limits.searchmoves.empty()) {
        std::vector<Move> wanted;
        for (const std::string &text : limits.searchmoves) {
            Move m;
            if (find_move(root, text, m)) wanted.push_back(m);
        }
        if (!wanted.empty()) moves = wanted;
    }

    Move best = {-1, -1};
    std::vector<Move> pv;

    if (!moves.empty()) {
        seen_positions = history;
        seen_positions.push_back(root.bb.hash(root.state));
        const std::size_t base_size = seen_positions.size();

        // sensible first guess, in case we are stopped straight away
        best = moves[0];
        pv = {best};
        int best_score = 0;
        int delta = INITIAL_DELTA;

        try {
            for (int d = 1; d <= limits.depth; ++d) {
                root_depth = d;
                // Place previous iteration's best move first for better cutoffs
                auto it = std::find(moves.begin(), moves.end(), best);
                if (it != moves.end()) std::rotate(moves.begin(), it, it + 1);

                int alpha = -INF, beta = INF;
                if (d > 2) {
                    alpha = best_score - delta;
                    beta  = best_score + delta;
                }

                while (true) {
                    const int window_alpha = alpha, window_beta = beta;
                    int search_alpha = window_alpha, search_beta = window_beta;
                    int iter_score = white ? -INF : INF;
                    Move iter_best = best;
                    int number = 0;

                    for (const Move &m : moves) {
                        number++;
                        if (now_ms() - search_start_ms > 1000)
                            say("info depth " + std::to_string(d) + " currmove " + move_to_uci(m)
                                + " currmovenumber " + std::to_string(number));
                        const Position next = apply_move(root, m);
                        const int v = minmax(next.bb, next.state, !white, d - 1, search_alpha, search_beta, 1);
                        if (white ? v > iter_score : v < iter_score) {
                            iter_score = v;
                            iter_best = m;
                        }
                        if (white) search_alpha = std::max(search_alpha, v);
                        else       search_beta  = std::min(search_beta, v);
                        if (search_beta <= search_alpha) break;
                    }

                    if (iter_score <= window_alpha) {
                        // Fail-low: widen window downward and re-search
                        report(d, sign * iter_score, white ? " upperbound" : " lowerbound", pv);
                        alpha = window_alpha - delta;
                        beta  = window_beta;
                        delta *= 2;
                    } else if (iter_score >= window_beta) {
                        // Fail-high: widen window upward and re-search
                        report(d, sign * iter_score, white ? " lowerbound" : " upperbound", pv);
                        alpha = window_alpha;
                        beta  = window_beta + delta;
                        delta *= 2;
                    } else {
                        best_score = iter_score;
                        best = iter_best;
                        delta = INITIAL_DELTA;
                        break;
                    }
                }

                pv = extract_pv(root, best, d);
                report(d, sign * best_score, "", pv);
                can_abort = true;   // depth 1 is done, so there is a searched move to play

                if (stop_requested) break;
                if (node_limit && nodes_searched >= node_limit) break;
                const int stm_score = sign * best_score;
                if (limits.mate && stm_score > MATE_BOUND && (MATE_SCORE - stm_score + 1) / 2 <= limits.mate) break;
                if (!pondering && limits.soft_ms >= 0) {
                    // a new iteration is unlikely to finish once half the budget has gone
                    if (moves.size() == 1 || now_ms() - clock_start_ms >= limits.soft_ms / 2) break;
                }
            }
        } catch (const SearchAborted &) {
            seen_positions.resize(base_size);
        }
    }

    // "go infinite" and "go ponder" must not answer until told to
    {
        std::unique_lock<std::mutex> lock(wait_mutex);
        wait_cv.wait(lock, [&] { return stop_requested || (!pondering && !limits.infinite); });
    }

    if (best.first < 0) {
        say("info depth 0 score " + std::string((white ? white_king_checked(root.bb) : black_king_checked(root.bb)) ? "mate 0" : "cp 0"));
        say("bestmove 0000");
        return;
    }
    std::string line = "bestmove " + move_to_uci(best);
    if (pv.size() > 1 && pv[0] == best) line += " ponder " + move_to_uci(pv[1]);
    say(line);
}

std::uint64_t perft(const Position &p, int depth) {
    if (depth == 0) return 1;
    std::uint64_t total = 0;
    for (const Move &m : legal_moves(p, true)) total += perft(apply_move(p, m), depth - 1);
    return total;
}

class Engine {
    Position position;
    std::vector<std::uint64_t> history;   // positions before the current one
    std::thread worker;
    bool worker_is_unbounded = false;     // infinite or ponder
    int move_overhead_ms = 30;

    void set_flags_and_wake(bool stop, bool ponder) {
        {
            std::lock_guard<std::mutex> lock(wait_mutex);
            stop_requested = stop;
            pondering = ponder;
        }
        wait_cv.notify_all();
    }

    void wait_for_search() {
        if (worker.joinable()) worker.join();
    }

    void stop_search() {
        set_flags_and_wake(true, false);
        wait_for_search();
    }

    void set_position(std::istringstream &in) {
        std::string token, fen;
        in >> token;
        if (token == "startpos") {
            fen = START_FEN;
            in >> token;               // "moves", if present
        } else if (token == "fen") {
            token.clear();
            std::string field;
            while (in >> field && field != "moves") fen += field + " ";
            token = field;
        } else {
            return;
        }

        if (!parse_fen(fen, position)) {
            say("info string invalid FEN, position unchanged");
            return;
        }
        history.clear();
        if (token != "moves") return;
        while (in >> token) {
            Move m;
            if (!find_move(position, token, m)) {
                say("info string illegal move " + token + ", ignoring the rest of the list");
                break;
            }
            history.push_back(position.bb.hash(position.state));
            position = apply_move(position, m);
        }
    }

    void go(std::istringstream &in) {
        static const char *KEYWORDS[] = {"searchmoves", "ponder", "wtime", "btime", "winc", "binc",
                                         "movestogo", "depth", "nodes", "mate", "movetime", "infinite", "perft"};
        Limits limits;
        long long wtime = -1, btime = -1, winc = 0, binc = 0, movestogo = 0, movetime = -1;
        bool ponder = false, reading_moves = false;
        int perft_depth = 0;
        std::string token;

        while (in >> token) {
            if (std::find(std::begin(KEYWORDS), std::end(KEYWORDS), token) == std::end(KEYWORDS)) {
                if (reading_moves) limits.searchmoves.push_back(token);
                continue;
            }
            reading_moves = token == "searchmoves";
            if (token == "ponder") ponder = true;
            else if (token == "infinite") limits.infinite = true;
            else if (!reading_moves) {
                long long value = 0;
                if (!(in >> value)) break;
                if (token == "wtime") wtime = value;
                else if (token == "btime") btime = value;
                else if (token == "winc") winc = value;
                else if (token == "binc") binc = value;
                else if (token == "movestogo") movestogo = value;
                else if (token == "movetime") movetime = value;
                else if (token == "depth") limits.depth = (int)std::max(1LL, std::min<long long>(value, MAX_DEPTH));
                else if (token == "nodes") limits.nodes = (std::uint64_t)std::max(1LL, value);
                else if (token == "mate") limits.mate = (int)value;
                else if (token == "perft") perft_depth = (int)value;
            }
        }

        if (perft_depth > 0) {
            std::uint64_t total = 0;
            for (const Move &m : legal_moves(position, true)) {
                const std::uint64_t n = perft(apply_move(position, m), perft_depth - 1);
                say(move_to_uci(m) + ": " + std::to_string(n));
                total += n;
            }
            say("Nodes searched: " + std::to_string(total));
            return;
        }

        const long long time_left = position.state.white_to_move ? wtime : btime;
        const long long increment = position.state.white_to_move ? winc : binc;
        if (movetime >= 0) {
            limits.hard_ms = std::max(1LL, movetime - move_overhead_ms);
        } else if (time_left >= 0) {
            const long long available = std::max(1LL, time_left - move_overhead_ms);
            const long long moves_left = movestogo > 0 ? movestogo : 30;
            limits.soft_ms = std::min(available, available / moves_left + increment * 3 / 4);
            limits.hard_ms = std::min(limits.soft_ms * 3, movestogo == 1 ? available : available / 2);
            limits.hard_ms = std::max(1LL, limits.hard_ms);
        }

        set_flags_and_wake(false, ponder);
        search_start_ms = now_ms();
        clock_start_ms = search_start_ms.load();
        worker_is_unbounded = limits.infinite || ponder ||
            (limits.hard_ms < 0 && limits.depth == MAX_DEPTH && !limits.nodes && !limits.mate);
        // a bare "go" has no limit at all, so treat it like "go infinite"
        if (worker_is_unbounded && !ponder) limits.infinite = true;
        worker = std::thread(run_search, position, history, limits);
    }

    void set_option(std::istringstream &in) {
        std::string token, name, value;
        in >> token;   // "name"
        while (in >> token && token != "value") name += (name.empty() ? "" : " ") + token;
        in >> value;
        for (char &c : name) c = (char)std::tolower((unsigned char)c);

        const int number = std::atoi(value.c_str());
        if (name == "hash") resize_tt(std::max(1, std::min(number, MAX_HASH_MB)));
        else if (name == "clear hash") clear_tt();
        else if (name == "move overhead") move_overhead_ms = std::max(0, std::min(number, 5000));
        else if (name != "ponder") say("info string unknown option " + name);
    }

public:
    Engine() {
        parse_fen(START_FEN, position);
        resize_tt(DEFAULT_HASH_MB);
    }

    void loop() {
        std::string line;
        bool quit = false;
        while (!quit && std::getline(std::cin, line)) {
            log_line("got ", line);
            std::istringstream in(line);
            std::string command;
            if (!(in >> command)) continue;

            if (command == "uci") {
                say(std::string("id name ") + ENGINE_NAME);
                say(std::string("id author ") + ENGINE_AUTHOR);
                say("option name Hash type spin default " + std::to_string(DEFAULT_HASH_MB)
                    + " min 1 max " + std::to_string(MAX_HASH_MB));
                say("option name Clear Hash type button");
                say("option name Ponder type check default false");
                say("option name Move Overhead type spin default 30 min 0 max 5000");
                say("uciok");
            }
            else if (command == "isready") say("readyok");
            else if (command == "stop") stop_search();
            else if (command == "quit") quit = true;
            else if (command == "ponderhit") {
                clock_start_ms = now_ms();       // our clock starts running now
                set_flags_and_wake(stop_requested, false);
            }
            else if (command == "ucinewgame") { stop_search(); clear_tt(); }
            else if (command == "position")   { stop_search(); set_position(in); }
            else if (command == "go")         { stop_search(); go(in); }
            else if (command == "setoption")  { stop_search(); set_option(in); }
            else if (command == "d")          { print_board(position.bb); }
            else if (command == "debug" || command == "register") { /* nothing to do */ }
            else say("info string unknown command " + command);
        }
        log_line("info", quit ? "quit received" : "input closed by the GUI");
        // If input was simply piped in, let a search with a fixed limit finish first
        if (!quit && !worker_is_unbounded) wait_for_search();
        stop_search();
    }
};

int main(int, char **argv) {
    const std::string program = argv[0];
    const auto slash = program.find_last_of("/\\");
    if (slash != std::string::npos) log_path = program.substr(0, slash + 1) + log_path;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);   // reading input must not flush cout while the search thread writes
    innit_zorbrist();
    log_line("info", "engine started");
#ifdef PLATYPUS_LOG
    for (int sig : {SIGSEGV, SIGILL, SIGFPE, SIGABRT}) std::signal(sig, log_crash);
    std::set_terminate(log_terminate);
#endif
    Engine engine;
    engine.loop();
    return 0;
}
