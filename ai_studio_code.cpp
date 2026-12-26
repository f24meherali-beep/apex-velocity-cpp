// ============================================================================
// APEX VELOCITY: Rule-Engine Edition
// A Professional C++17 Interactive Racing Game built upon:
//   1. "How to Write a Standard Game Rulebook" (dV Games / Tom Werneck)
//   2. "The Rule Book: The Building Blocks of Games" (Stenros & Montola)
//
// Features: User ID & Password Auth, Salted Hashing, Save Integrity Anti-Cheat,
// EULA Consent, Parental Screen-Time Limit, 5 Progressive Levels, 2 Variants,
// 3 Internal Challenge Contracts, Garage Customization, Leaderboard, and a
// 6-Page Interactive Official Rulebook.
// ============================================================================

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
  #define NOMINMAX
  #define WIN32_LEAN_AND_MEAN
  #include <conio.h>
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/select.h>
  #include <termios.h>
  #include <unistd.h>
#endif

// ----------------------------------------------------------------------------
// 1. PLATFORM ABSTRACTION & ANSI TERMINAL UI ENGINE
// ----------------------------------------------------------------------------

enum KeyCode {
    KEY_NONE = 0,
    KEY_UP = 1001,
    KEY_DOWN = 1002,
    KEY_LEFT = 1003,
    KEY_RIGHT = 1004,
    KEY_ENTER = 1005,
    KEY_BACKSPACE = 1006,
    KEY_ESC = 27
};

namespace UI {
    const std::string RESET   = "\033[0m";
    const std::string BOLD    = "\033[1m";
    const std::string DIM     = "\033[2m";
    const std::string RED     = "\033[91m";
    const std::string GREEN   = "\033[92m";
    const std::string YELLOW  = "\033[93m";
    const std::string BLUE    = "\033[94m";
    const std::string MAGENTA = "\033[95m";
    const std::string CYAN    = "\033[96m";
    const std::string WHITE   = "\033[97m";
    const std::string GRAY    = "\033[90m";
    const std::string BG_DARK = "\033[40m";
    const std::string BG_BLUE = "\033[44m";
    const std::string BG_RED  = "\033[41m";

#ifndef _WIN32
    struct termios origTermios;
    bool rawEnabled = false;
#endif

    void setRawMode(bool enable) {
#ifdef _WIN32
        (void)enable;
#else
        if (enable && !rawEnabled) {
            tcgetattr(STDIN_FILENO, &origTermios);
            struct termios raw = origTermios;
            raw.c_lflag &= ~(ICANON | ECHO);
            raw.c_cc[VMIN] = 0;
            raw.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &raw);
            rawEnabled = true;
        } else if (!enable && rawEnabled) {
            tcsetattr(STDIN_FILENO, TCSANOW, &origTermios);
            rawEnabled = false;
        }
#endif
    }

    void initTerminal() {
#ifdef _WIN32
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hOut != INVALID_HANDLE_VALUE) {
            DWORD mode = 0;
            if (GetConsoleMode(hOut, &mode)) {
                SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
            }
        }
#endif
        setRawMode(true);
        std::cout << "\033[?25l\033[2J\033[H" << std::flush;
    }

    void restoreTerminal() {
        setRawMode(false);
        std::cout << RESET << "\033[?25h\n" << std::flush;
    }

    void clearScreen() {
        std::cout << "\033[2J\033[H" << std::flush;
    }

    int getKey() {
#ifdef _WIN32
        if (!_kbhit()) return KEY_NONE;
        int ch = _getch();
        if (ch == 0 || ch == 224) {
            int ch2 = _getch();
            switch (ch2) {
                case 72: return KEY_UP;
                case 80: return KEY_DOWN;
                case 75: return KEY_LEFT;
                case 77: return KEY_RIGHT;
                default: return KEY_NONE;
            }
        }
        if (ch == 27) return KEY_ESC;
        if (ch == '\r' || ch == '\n') return KEY_ENTER;
        if (ch == 8 || ch == 127) return KEY_BACKSPACE;
        return ch;
#else
        struct timeval tv{0, 0};
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(STDIN_FILENO, &fds);
        if (select(STDIN_FILENO + 1, &fds, nullptr, nullptr, &tv) <= 0) return KEY_NONE;
        unsigned char ch = 0;
        if (read(STDIN_FILENO, &ch, 1) <= 0) return KEY_NONE;
        if (ch == 27) {
            struct timeval tv2{0, 12000};
            fd_set fds2;
            FD_ZERO(&fds2);
            FD_SET(STDIN_FILENO, &fds2);
            if (select(STDIN_FILENO + 1, &fds2, nullptr, nullptr, &tv2) > 0) {
                unsigned char seq1 = 0, seq2 = 0;
                if (read(STDIN_FILENO, &seq1, 1) > 0 && seq1 == '[') {
                    if (read(STDIN_FILENO, &seq2, 1) > 0) {
                        if (seq2 == 'A') return KEY_UP;
                        if (seq2 == 'B') return KEY_DOWN;
                        if (seq2 == 'C') return KEY_RIGHT;
                        if (seq2 == 'D') return KEY_LEFT;
                    }
                }
                return KEY_NONE;
            }
            return KEY_ESC;
        }
        if (ch == '\r' || ch == '\n') return KEY_ENTER;
        if (ch == 8 || ch == 127) return KEY_BACKSPACE;
        return static_cast<int>(ch);
#endif
    }

    int waitKey() {
        while (true) {
            int k = getKey();
            if (k != KEY_NONE) return k;
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    }

    void flushInput() {
        while (getKey() != KEY_NONE) {}
    }

    // Visual column width ignoring ANSI escape sequences and UTF-8 continuation bytes
    int visLen(const std::string& s) {
        int len = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == 0x1B) {
                ++i;
                while (i < s.size() && s[i] != 'm') ++i;
                continue;
            }
            if ((c & 0xC0) != 0x80) ++len;
        }
        return len;
    }

    std::string padRight(const std::string& s, int width) {
        int v = visLen(s);
        if (v >= width) return s;
        return s + std::string(width - v, ' ');
    }

    std::string centerText(const std::string& s, int width) {
        int v = visLen(s);
        if (v >= width) return s;
        int left = (width - v) / 2;
        int right = width - v - left;
        return std::string(left, ' ') + s + std::string(right, ' ');
    }

    std::string makeBar(double ratio, int width, const std::string& fillCol) {
        ratio = std::max(0.0, std::min(1.0, ratio));
        int filled = static_cast<int>(std::round(ratio * width));
        std::string out = fillCol;
        for (int i = 0; i < filled; ++i) out += "█";
        out += GRAY;
        for (int i = filled; i < width; ++i) out += "░";
        out += RESET;
        return out;
    }

    // Interactive line reader supporting password masking & ESC cancellation
    bool promptLine(const std::string& label, std::string& out, bool mask, int maxLen = 20, bool allowAlnumOnly = false) {
        out.clear();
        std::cout << "\033[?25h" << std::flush;
        while (true) {
            std::cout << "\r  " << CYAN << label << RESET << " ";
            if (mask) {
                std::cout << YELLOW << std::string(out.size(), '*') << RESET;
            } else {
                std::cout << WHITE << out << RESET;
            }
            std::cout << std::string(std::max(0, maxLen - static_cast<int>(out.size()) + 4), ' ');
            // Move cursor back after typed text
            std::cout << "\r  " << CYAN << label << RESET << " ";
            if (mask) std::cout << YELLOW << std::string(out.size(), '*') << RESET;
            else      std::cout << WHITE << out << RESET;
            std::cout << std::flush;

            int k = waitKey();
            if (k == KEY_ESC) {
                std::cout << "\033[?25l" << std::flush;
                return false;
            }
            if (k == KEY_ENTER) {
                std::cout << "\033[?25l\n" << std::flush;
                return true;
            }
            if (k == KEY_BACKSPACE) {
                if (!out.empty()) out.pop_back();
            } else if (k >= 32 && k <= 126 && static_cast<int>(out.size()) < maxLen) {
                char c = static_cast<char>(k);
                if (allowAlnumOnly) {
                    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_') {
                        out.push_back(c);
                    }
                } else if (c != '|') {
                    out.push_back(c);
                }
            }
        }
    }

    void drawBanner(const std::string& subtitle) {
        std::cout << CYAN << BOLD
                  << "╔════════════════════════════════════════════════════════════════════════════╗\n"
                  << "║" << centerText(YELLOW + "APEX VELOCITY" + CYAN + "  —  " + WHITE + subtitle, 76) << CYAN << "║\n"
                  << "╚════════════════════════════════════════════════════════════════════════════╝\n"
                  << RESET;
    }
}

// ----------------------------------------------------------------------------
// 2. DATA MODELS, CRYPTO HASHING, PERSISTENCE & EXTERNAL REGULATION
// ----------------------------------------------------------------------------

const std::string DB_FILE = "apex_users.db";

uint64_t fnv1a64(const std::string& input) {
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : input) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string hashPassword(const std::string& userId, const std::string& password) {
    uint64_t h = fnv1a64("APEX_SALT_V1::" + userId + "::" + password);
    std::ostringstream oss;
    oss << std::hex << std::setw(16) << std::setfill('0') << h;
    return oss.str();
}

struct CarSpec {
    std::string name;
    std::string badge;
    int maxShieldBonus;
    double fuelEfficiency; // lower is better
    std::string colorCode;
    int unlockCost;
};

const std::vector<CarSpec> GARAGE_CARS = {
    {"Striker S1",    "R01", 0, 1.00, UI::CYAN,    0},
    {"Viper GT-R",    "VGT", 1, 0.92, UI::YELLOW,  600},
    {"Apex Phantom",  "APX", 1, 0.85, UI::MAGENTA, 1500}
};

struct UserProfile {
    std::string userId;
    std::string passHash;
    int carIndex = 0;
    int unlockedMask = 1; // bitmask of owned cars
    int unlockedLevel = 1;
    long long highScore = 0;
    int coins = 200;
    int totalRaces = 0;
    int cleanRaces = 0;
    int dnfCount = 0;
    int timeLimitMin = 0; // 0 = Unlimited (External Regulation timer)
    bool eulaAccepted = true;
    bool tampered = false; // Anti-cheat flag

    std::string computeChecksum() const {
        std::ostringstream oss;
        oss << userId << "|" << passHash << "|" << carIndex << "|" << unlockedMask << "|"
            << unlockedLevel << "|" << highScore << "|" << coins << "|" << totalRaces << "|"
            << cleanRaces << "|" << dnfCount << "|" << timeLimitMin << "|" << (eulaAccepted ? 1 : 0)
            << "|APEX_LUDOLOGY_INTEGRITY_2026";
        uint64_t h = fnv1a64(oss.str());
        std::ostringstream hexOut;
        hexOut << std::hex << std::setw(16) << std::setfill('0') << h;
        return hexOut.str();
    }
};

class Database {
public:
    std::vector<UserProfile> users;

    void load() {
        users.clear();
        std::ifstream in(DB_FILE);
        if (!in.is_open()) return;
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::vector<std::string> parts;
            std::stringstream ss(line);
            std::string item;
            while (std::getline(ss, item, '|')) parts.push_back(item);
            if (parts.size() != 13) continue;
            try {
                UserProfile u;
                u.userId        = parts[0];
                u.passHash      = parts[1];
                u.carIndex      = std::stoi(parts[2]);
                u.unlockedMask  = std::stoi(parts[3]);
                u.unlockedLevel = std::stoi(parts[4]);
                u.highScore     = std::stoll(parts[5]);
                u.coins         = std::stoi(parts[6]);
                u.totalRaces    = std::stoi(parts[7]);
                u.cleanRaces    = std::stoi(parts[8]);
                u.dnfCount      = std::stoi(parts[9]);
                u.timeLimitMin  = std::stoi(parts[10]);
                u.eulaAccepted  = (std::stoi(parts[11]) != 0);
                std::string sig = parts[12];
                u.tampered      = (u.computeChecksum() != sig);
                u.carIndex      = std::max(0, std::min(static_cast<int>(GARAGE_CARS.size()) - 1, u.carIndex));
                u.unlockedLevel = std::max(1, std::min(5, u.unlockedLevel));
                users.push_back(u);
            } catch (...) {
                // Skip malformed lines
            }
        }
    }

    void save() const {
        std::ofstream out(DB_FILE, std::ios::trunc);
        for (const auto& u : users) {
            out << u.userId << "|" << u.passHash << "|" << u.carIndex << "|" << u.unlockedMask << "|"
                << u.unlockedLevel << "|" << u.highScore << "|" << u.coins << "|" << u.totalRaces << "|"
                << u.cleanRaces << "|" << u.dnfCount << "|" << u.timeLimitMin << "|"
                << (u.eulaAccepted ? 1 : 0) << "|" << u.computeChecksum() << "\n";
        }
    }

    int findIndex(const std::string& id) const {
        for (size_t i = 0; i < users.size(); ++i) {
            if (users[i].userId == id) return static_cast<int>(i);
        }
        return -1;
    }
};

// ----------------------------------------------------------------------------
// 3. LEVEL DEFINITIONS, INTERNAL RULES & VARIANTS
// ----------------------------------------------------------------------------

struct LevelSpec {
    int id;
    std::string name;
    std::string theme;
    int lanes;
    int targetDistance;     // meters
    int baseTickMs;         // lower = faster pace
    int spawnRatePercent;   // traffic density
    int barrierChance;      // % of spawns that are static barriers
    bool laneSwitchAI;      // whether traffic switches lanes
    double fuelDrainScale;
    std::string tutorialTip;
};

const std::vector<LevelSpec> LEVELS = {
    {1, "City Warm-Up",       "LEARN TO PLAY", 3, 1000, 62, 22, 0,  false, 0.85,
     "L1 TIP: Use A/D to steer, W/S for speed. Grab [F] Fuel & [$] Coins!"},
    {2, "Sunset Highway",     "INTERMEDIATE",  4, 1800, 54, 28, 8,  true,  0.95,
     "L2 TIP: Watch [<]/[>] blinkers! Traffic now signals before changing lanes."},
    {3, "Alpine Pass",        "CHALLENGING",   4, 2500, 48, 33, 20, true,  1.05,
     "L3 TIP: Static [X] Road Barriers appear! Feather speed with S to weave."},
    {4, "Midnight Neon",      "HARD",          5, 3200, 43, 38, 22, true,  1.12,
     "L4 TIP: 5-Lane Express! Save Nitro [SPACE] to blast past traffic walls."},
    {5, "Apex Grand Prix",    "CHAMPIONSHIP",  5, 4000, 38, 44, 25, true,  1.20,
     "L5 FINALS: High-velocity Rival Pace Cars & strict fuel management!"}
};

enum GameVariant {
    VARIANT_STANDARD = 0,     // 3 Base Shields, 1.0x Score
    VARIANT_SUDDEN_DEATH = 1  // 1 Shield only, 2.0x Score
};

struct InternalChallenge {
    bool zeroContact = false; // Finish with 0 Traffic/Barrier hits (+50% score)
    bool noNitro     = false; // Finish without activating Nitro (+30% score)
    bool hyperMiler  = false; // Finish with >= 35% Fuel (+25% score)
};

// ----------------------------------------------------------------------------
// 4. INTERACTIVE OFFICIAL RULEBOOK (PDF 1 + PDF 2 SYNTHESIS)
// ----------------------------------------------------------------------------

void showRulebook() {
    int page = 0;
    const int totalPages = 6;

    while (true) {
        UI::clearScreen();
        UI::drawBanner("OFFICIAL RULEBOOK & LUDOLOGY GUIDE (Page " + std::to_string(page + 1) + "/" + std::to_string(totalPages) + ")");

        if (page == 0) {
            std::cout << UI::YELLOW << UI::BOLD << "  [1] PLAYERS, AGE & SPIRIT OF THE GAME\n" << UI::RESET;
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
            std::cout << "  * Players        : 1 Active Driver per race (Local Multi-User Leaderboard)\n";
            std::cout << "  * Recommended Age: 8+ (Parental Screen-Time controls available in Settings)\n\n";
            std::cout << UI::CYAN << UI::BOLD << "  [2] AIM OF THE GAME\n" << UI::RESET;
            std::cout << "  Pilot your Racer through 5 escalating highway tiers, managing Fuel, Shields,\n";
            std::cout << "  and Nitro to reach the Finish Line. True mastery balances raw speed with\n";
            std::cout << "  precision overtaking and clean sportspersonship.\n\n";
            std::cout << UI::GREEN << UI::BOLD << "  LEARN TO PLAY vs. RULES REFERENCE (Stenros & Montola)\n" << UI::RESET;
            std::cout << "  * New drivers learn through Level 1 'Virgin Play' prompts on the HUD.\n";
            std::cout << "  * Veteran drivers consult Pages 3-4 as an exact Formal Rules Reference.\n";
        } else if (page == 1) {
            std::cout << UI::YELLOW << UI::BOLD << "  [3] PREPARATION & COMPONENTS (SETUP BEFORE PLAY)\n" << UI::RESET;
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
            std::cout << "  Before entering the track, complete these sequential preparation steps:\n";
            std::cout << "    1. External Consent & ID : Accept EULA and sign in with User ID & Pass.\n";
            std::cout << "    2. Garage Selection      : Equip an unlocked Racer (e.g., Striker S1).\n";
            std::cout << "    3. Variant & Challenges  : Choose Standard/Sudden Death & Internal Goals.\n";
            std::cout << "    4. Track Components      :\n";
            std::cout << "       - " << UI::CYAN << "[Racer]" << UI::RESET << "  Your vehicle (2 rows tall). Controlled via A/D/W/S/SPACE.\n";
            std::cout << "       - " << UI::RED  << "[Traffic]" << UI::RESET << " Rival cars moving down-track (may blink < or > to shift).\n";
            std::cout << "       - " << UI::GRAY << "[X]" << UI::RESET << "       Static Road Barriers occupying 1 lane.\n";
            std::cout << "       - " << UI::GREEN << "[F]" << UI::RESET << " Fuel (+30%) | " << UI::MAGENTA << "[N]" << UI::RESET << " Nitro (+50%) | "
                      << UI::BLUE << "[S]" << UI::RESET << " Shield (+1) | " << UI::YELLOW << "[$]" << UI::RESET << " Coin (+100 pts).\n";
        } else if (page == 2) {
            std::cout << UI::YELLOW << UI::BOLD << "  [4] COURSE OF THE GAME — TWO-COLUMN FORMAL RULES\n" << UI::RESET;
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
            auto row = [](const std::string& hdr, const std::string& rule) {
                std::cout << "  " << UI::CYAN << UI::padRight(hdr, 18) << UI::RESET << " │ " << rule << "\n";
            };
            row("1. Launch",       "Your Racer starts in the center lane at 100 km/h with full Fuel.");
            row("2. Steering",     "Press A / Left or D / Right to shift 1 lane within road edges.");
            row("3. Throttle",     "Press W / Up to accelerate (+20 km/h) or S / Down to brake.");
            row("4. Nitro Boost",  "At 100% Nitro, press SPACE for a 2.5s high-speed surge & shield.");
            row("5. Fuel Burn",    "Every tick drains Fuel proportional to speed. Grab [F] to refuel.");
            row("6. Overtaking",   "Passing Traffic in an adjacent lane at >=160 km/h awards +40 pts.");
            row("7. Collisions",   "Hitting Traffic or Barrier costs 1 Shield, resets speed, and");
            row("",                "grants 1.0s recovery frames (preventing double-hit ambiguity).");
            row("8. Consistent",   "Terms remain fixed: Racer, Traffic, Barrier, Pickup, Shield.");
        } else if (page == 3) {
            std::cout << UI::YELLOW << UI::BOLD << "  [5] END OF THE GAME & VICTORY CONDITIONS\n" << UI::RESET;
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
            std::cout << "  * LEVEL VICTORY : Reach Target Distance with Fuel > 0% and Shields > 0.\n";
            std::cout << "  * DEFEAT (DNF)  : Shields reach 0 (Wrecked), Fuel hits 0%, or Quit early.\n";
            std::cout << "  * TIE-BREAKER   : Leaderboard ranks by High Score, then Clean Races.\n\n";
            std::cout << UI::GREEN << UI::BOLD << "  [6] STRATEGY TIPS (AVOID BEGINNER MISTAKES)\n" << UI::RESET;
            std::cout << "  * Don't hold W blindly: 240 km/h drains Fuel rapidly and reduces reaction.\n";
            std::cout << "  * Save Nitro [SPACE] for Level 3-5 choke points where Barriers cluster.\n\n";
            std::cout << UI::CYAN << UI::BOLD << "  [7] GAME EXAMPLE (SECOND-BY-SECOND)\n" << UI::RESET;
            std::cout << "  > You cruise at 180 km/h in Lane 2. Traffic in Lane 3 flashes '<' (left).\n";
            std::cout << "  > You tap [A] to enter Lane 1, pass cleanly for a +40 Near-Miss Bonus,\n";
            std::cout << "  > then scoop up [F] Fuel (+30%) to sustain your pace to the Finish.\n";
        } else if (page == 4) {
            std::cout << UI::YELLOW << UI::BOLD << "  [8] SPECIAL RULES FOR OTHER MODES\n" << UI::RESET;
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
            std::cout << "  * Local Multi-Driver Rivalry: Multiple players create separate User IDs\n";
            std::cout << "    on the same computer to compete on the Integrity-Verified Hall of Fame.\n";
            std::cout << "  * Endless Apex Replay: Cleared levels may be replayed to farm Coins or\n";
            std::cout << "    complete stricter Internal Challenge Contracts.\n\n";
            std::cout << UI::MAGENTA << UI::BOLD << "  [9] GAME VARIANTS (WARNING: KEPT STRICTLY LIMITED)\n" << UI::RESET;
            std::cout << "  Following dV Games' warning not to overwhelm players with excessive variants,\n";
            std::cout << "  only TWO balanced rulesets exist:\n";
            std::cout << "    1. STANDARD PRO     : 3 Base Shields (+Car bonus), 1.0x Score Multiplier.\n";
            std::cout << "    2. SUDDEN DEATH APEX: 1 Shield total (zero margin for error), 2.0x Score.\n";
        } else if (page == 5) {
            std::cout << UI::YELLOW << UI::BOLD << "  LUDOLOGY ARCHITECTURE: 5 BUILDING BLOCKS OF RULES\n" << UI::RESET;
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
            std::cout << "  1. " << UI::CYAN << "FORMAL RULES" << UI::RESET << "        : Explicit win/loss/collision rules & Pause arbitration.\n";
            std::cout << "  2. " << UI::GREEN << "INTERNAL RULES" << UI::RESET << "      : Self-imposed Zero-Contact, No-Nitro, & Hyper-Miler\n";
            std::cout << "                           challenges + Garage customization for self-expression.\n";
            std::cout << "  3. " << UI::YELLOW << "SOCIAL RULES" << UI::RESET << "        : Fair-play ethos, Clean-Race honors, and DNF logging\n";
            std::cout << "                           against rage-quitting.\n";
            std::cout << "  4. " << UI::RED << "EXTERNAL REGULATION" << UI::RESET << " : EULA consent, User ID/Pass login, Parental Screen-\n";
            std::cout << "                           Time limit, and Anti-Cheat save-file checksums.\n";
            std::cout << "  5. " << UI::MAGENTA << "MATERIAL RULES" << UI::RESET << "      : 'Code as Law' — physics loop, fuel burn curves,\n";
            std::cout << "                           keyboard latency, and guaranteed-solvable lane spawns.\n";
        }

        std::cout << "\n  " << UI::GRAY << "──────────────────────────────────────────────────────────────────────────\n" << UI::RESET;
        std::cout << "  " << UI::WHITE << "[A/Left] Prev Page   [D/Right] Next Page   [ESC/Enter] Return" << UI::RESET << std::flush;

        int k = UI::waitKey();
        if (k == KEY_LEFT || k == 'a' || k == 'A') {
            page = (page + totalPages - 1) % totalPages;
        } else if (k == KEY_RIGHT || k == 'd' || k == 'D') {
            page = (page + 1) % totalPages;
        } else if (k == KEY_ESC || k == KEY_ENTER || k == 'q' || k == 'Q') {
            break;
        }
    }
}

// ----------------------------------------------------------------------------
// 5. LIVE RACING ENGINE (MATERIAL RULES + REAL-TIME TWO-COLUMN HUD)
// ----------------------------------------------------------------------------

enum EntityType {
    ENT_TRAFFIC,
    ENT_RIVAL,
    ENT_BARRIER,
    ENT_FUEL,
    ENT_NITRO,
    ENT_SHIELD,
    ENT_COIN
};

struct TrackEntity {
    EntityType type;
    int lane;
    double y;         // vertical position 0..17
    double speedDiff; // relative downward speed
    int shiftDir = 0; // -1 left, 0 none, +1 right
    int shiftTimer = 0;
    bool rewarded = false;
    bool dead = false;
};

struct RaceResult {
    bool victory = false;
    bool aborted = false;
    long long finalScore = 0;
    int coinsEarned = 0;
    int collisions = 0;
    bool nitroUsed = false;
    double fuelRemaining = 0.0;
    double elapsedSec = 0.0;
    int challengesCleared = 0;
    std::string reason;
};

RaceResult runRace(const LevelSpec& lvl,
                   const UserProfile& user,
                   GameVariant variant,
                   const InternalChallenge& chal,
                   std::chrono::steady_clock::time_point sessionStart) {
    RaceResult res;
    std::mt19937 rng(static_cast<unsigned int>(std::chrono::steady_clock::now().time_since_epoch().count()));

    const CarSpec& car = GARAGE_CARS[user.carIndex];
    const int TRACK_ROWS = 18;
    const int LANE_W = 6;

    int playerLane = lvl.lanes / 2;
    double speed = 110.0; // km/h (80..240)
    const double minSpeed = 80.0;
    const double maxSpeed = 230.0 + lvl.id * 10.0;

    double distance = 0.0;
    double fuel = 100.0;
    int maxShields = (variant == VARIANT_SUDDEN_DEATH) ? 1 : (3 + car.maxShieldBonus);
    int shields = maxShields;
    double nitroCharge = 50.0;
    int nitroTimer = 0; // ticks remaining
    int invulnTimer = 0;

    long long baseScore = 0;
    int coinsPicked = 0;
    int overtakes = 0;
    int collisions = 0;
    bool usedNitro = false;

    std::vector<TrackEntity> entities;
    int spawnCooldown = 0;
    int tickCount = 0;
    std::string eventBanner = lvl.tutorialTip;
    int eventTimer = 90;

    auto raceStart = std::chrono::steady_clock::now();
    UI::flushInput();

    while (true) {
        auto frameStart = std::chrono::steady_clock::now();
        ++tickCount;

        // Check External Regulation: Parental Session Timer
        if (user.timeLimitMin > 0) {
            auto elapsedMin = std::chrono::duration_cast<std::chrono::minutes>(frameStart - sessionStart).count();
            if (elapsedMin >= user.timeLimitMin) {
                res.victory = false;
                res.aborted = true;
                res.reason = "External Regulation: Screen-Time Limit Reached!";
                break;
            }
        }

        // Handle Player Input
        int key;
        while ((key = UI::getKey()) != KEY_NONE) {
            if (key == KEY_LEFT || key == 'a' || key == 'A') {
                if (playerLane > 0) --playerLane;
            } else if (key == KEY_RIGHT || key == 'd' || key == 'D') {
                if (playerLane < lvl.lanes - 1) ++playerLane;
            } else if (key == KEY_UP || key == 'w' || key == 'W') {
                speed = std::min(maxSpeed, speed + 15.0);
            } else if (key == KEY_DOWN || key == 's' || key == 'S') {
                speed = std::max(minSpeed, speed - 18.0);
            } else if (key == ' ') {
                if (nitroCharge >= 100.0 && nitroTimer == 0) {
                    nitroCharge = 0.0;
                    nitroTimer = 50; // 2.5 seconds @ 20 FPS
                    usedNitro = true;
                    eventBanner = "NITRO SURGE ENGAGED! Ram-Shield & Max Speed!";
                    eventTimer = 45;
                } else if (nitroTimer == 0) {
                    eventBanner = "Nitro not ready! Collect [N] canisters (100% required).";
                    eventTimer = 30;
                }
            } else if (key == 'p' || key == 'P' || key == KEY_ESC) {
                // Pause & Arbitration Menu
                UI::clearScreen();
                UI::drawBanner("RACE PAUSED — FORMAL ARBITRATION");
                std::cout << "\n  [1] Resume Race\n";
                std::cout << "  [2] Consult Official Rulebook\n";
                std::cout << "  [3] Forfeit / Abandon Race (Logged as Social DNF)\n\n";
                std::cout << "  Select option: " << std::flush;
                int pk = UI::waitKey();
                if (pk == '2') {
                    showRulebook();
                } else if (pk == '3') {
                    res.aborted = true;
                    res.reason = "Driver forfeited mid-race (DNF logged).";
                    res.fuelRemaining = fuel;
                    res.collisions = collisions;
                    res.nitroUsed = usedNitro;
                    res.elapsedSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - raceStart).count();
                    return res;
                }
                UI::clearScreen();
            }
        }

        // Physics & Material Rules update
        double effectiveSpeed = (nitroTimer > 0) ? (maxSpeed + 60.0) : speed;
        if (nitroTimer > 0) --nitroTimer;
        if (invulnTimer > 0) --invulnTimer;
        if (eventTimer > 0) --eventTimer;

        double distStep = effectiveSpeed * 0.025; // meters per 50ms tick
        distance += distStep;
        baseScore += static_cast<long long>(distStep * 0.5);

        // Fuel consumption curve
        double fuelBurn = (0.045 + (effectiveSpeed / 260.0) * 0.075) * lvl.fuelDrainScale * car.fuelEfficiency;
        if (nitroTimer > 0) fuelBurn *= 0.6;
        fuel = std::max(0.0, fuel - fuelBurn);

        // Passive Nitro trickle
        if (nitroTimer == 0) {
            nitroCharge = std::min(100.0, nitroCharge + 0.18);
        }

        // Spawn Entities safely (Material Rule: never block all lanes simultaneously)
        if (spawnCooldown > 0) {
            --spawnCooldown;
        } else {
            int roll = static_cast<int>(rng() % 100);
            if (roll < lvl.spawnRatePercent) {
                // Count lanes already occupied near top (y < 4.0)
                std::vector<bool> blocked(lvl.lanes, false);
                int blockedCount = 0;
                for (const auto& e : entities) {
                    if (!e.dead && e.y < 4.5 && (e.type == ENT_TRAFFIC || e.type == ENT_RIVAL || e.type == ENT_BARRIER)) {
                        if (!blocked[e.lane]) {
                            blocked[e.lane] = true;
                            ++blockedCount;
                        }
                    }
                }
                int lane = static_cast<int>(rng() % lvl.lanes);
                int kindRoll = static_cast<int>(rng() % 100);

                TrackEntity ent;
                ent.lane = lane;
                ent.y = 0.0;

                if (kindRoll < 28) {
                    // Pickups
                    int pRoll = static_cast<int>(rng() % 100);
                    if (fuel < 45.0 && pRoll < 55) ent.type = ENT_FUEL;
                    else if (pRoll < 32) ent.type = ENT_FUEL;
                    else if (pRoll < 55) ent.type = ENT_NITRO;
                    else if (pRoll < 70 && shields < maxShields) ent.type = ENT_SHIELD;
                    else ent.type = ENT_COIN;
                    ent.speedDiff = effectiveSpeed * 0.0045;
                    entities.push_back(ent);
                    spawnCooldown = 4;
                } else if (blockedCount < lvl.lanes - 1) {
                    // Obstacle / Traffic (ensure >=1 open lane)
                    int bRoll = static_cast<int>(rng() % 100);
                    if (bRoll < lvl.barrierChance) {
                        ent.type = ENT_BARRIER;
                        ent.speedDiff = effectiveSpeed * 0.0052;
                    } else if (lvl.id == 5 && (rng() % 100) < 30) {
                        ent.type = ENT_RIVAL;
                        ent.speedDiff = std::max(0.18, (effectiveSpeed - 125.0) * 0.0038);
                    } else {
                        ent.type = ENT_TRAFFIC;
                        ent.speedDiff = std::max(0.20, (effectiveSpeed - 95.0) * 0.0042);
                        if (lvl.laneSwitchAI && (rng() % 100) < 30) {
                            ent.shiftDir = (rng() % 2 == 0) ? -1 : 1;
                            if ((ent.lane == 0 && ent.shiftDir == -1) ||
                                (ent.lane == lvl.lanes - 1 && ent.shiftDir == 1)) {
                                ent.shiftDir = -ent.shiftDir;
                            }
                            ent.shiftTimer = 14 + static_cast<int>(rng() % 12);
                        }
                    }
                    entities.push_back(ent);
                    spawnCooldown = 5;
                }
            }
        }

        // Update Entities & Resolve Collisions
        for (auto& e : entities) {
            if (e.dead) continue;
            // Adjust relative drop speed slightly if player accelerated
            double moveRate = e.speedDiff * (effectiveSpeed / 140.0);
            e.y += std::max(0.16, moveRate);

            // Telegraphed AI lane shift
            if (e.shiftDir != 0 && e.y > 2.0 && e.y < 12.0) {
                --e.shiftTimer;
                if (e.shiftTimer == 0) {
                    int targetLane = e.lane + e.shiftDir;
                    if (targetLane >= 0 && targetLane < lvl.lanes) {
                        bool occupied = false;
                        for (const auto& other : entities) {
                            if (&other != &e && !other.dead && other.lane == targetLane && std::abs(other.y - e.y) < 3.0) {
                                occupied = true;
                                break;
                            }
                        }
                        if (!occupied) e.lane = targetLane;
                    }
                    e.shiftDir = 0;
                }
            }

            int row = static_cast<int>(std::round(e.y));
            bool isObstacle = (e.type == ENT_TRAFFIC || e.type == ENT_RIVAL || e.type == ENT_BARRIER);

            // Near-miss Overtake Bonus (Social/Skill Rule)
            if (isObstacle && !e.rewarded && row >= 15 && row <= 16 && e.lane != playerLane &&
                std::abs(e.lane - playerLane) == 1 && effectiveSpeed >= 155.0) {
                e.rewarded = true;
                ++overtakes;
                baseScore += 40;
            }

            // Collision with Player (Player occupies rows 15..16)
            bool hitZone = isObstacle ? (row >= 14 && row <= 16) : (row >= 15 && row <= 16);
            if (hitZone && e.lane == playerLane) {
                if (e.type == ENT_FUEL) {
                    fuel = std::min(100.0, fuel + 30.0);
                    baseScore += 50;
                    eventBanner = "+30% FUEL RECOVERED!";
                    eventTimer = 25;
                    e.dead = true;
                } else if (e.type == ENT_NITRO) {
                    nitroCharge = std::min(100.0, nitroCharge + 50.0);
                    baseScore += 50;
                    eventBanner = "+50% NITRO CANISTER!";
                    eventTimer = 25;
                    e.dead = true;
                } else if (e.type == ENT_SHIELD) {
                    if (shields < maxShields) ++shields;
                    baseScore += 75;
                    eventBanner = "+1 SHIELD INTEGRITY RESTORED!";
                    eventTimer = 25;
                    e.dead = true;
                } else if (e.type == ENT_COIN) {
                    ++coinsPicked;
                    baseScore += 100;
                    eventBanner = "+1 COIN (+100 pts)!";
                    eventTimer = 20;
                    e.dead = true;
                } else if (isObstacle) {
                    if (nitroTimer > 0) {
                        // Nitro ram shield smashes past obstacle
                        baseScore += 80;
                        eventBanner = "NITRO SMASH! Obstacle cleared (+80 pts)!";
                        eventTimer = 25;
                        e.dead = true;
                    } else if (invulnTimer == 0) {
                        --shields;
                        ++collisions;
                        speed = minSpeed;
                        invulnTimer = 22;
                        eventBanner = "IMPACT! -1 Shield & Speed Reset!";
                        eventTimer = 35;
                        e.dead = true;
                    }
                }
            }

            if (e.y >= TRACK_ROWS) e.dead = true;
        }

        entities.erase(std::remove_if(entities.begin(), entities.end(),
                                      [](const TrackEntity& e) { return e.dead; }),
                       entities.end());

        // Check End Conditions (Formal Rules)
        if (distance >= lvl.targetDistance) {
            res.victory = true;
            res.reason = "Finish Line Crossed!";
            break;
        }
        if (shields <= 0) {
            res.victory = false;
            res.reason = "WRECKED — All Shields Depleted!";
            break;
        }
        if (fuel <= 0.0) {
            res.victory = false;
            res.reason = "OUT OF FUEL — Stranded on Track!";
            break;
        }

        // Build Grid & Two-Column Buffered Frame
        std::vector<std::string> trackLines(TRACK_ROWS);
        for (int r = 0; r < TRACK_ROWS; ++r) {
            std::string rowStr = UI::CYAN + "║" + UI::RESET;
            bool dashVisible = ((r + tickCount) % 3 != 0);
            for (int l = 0; l < lvl.lanes; ++l) {
                std::string cell = "     ";
                // Check player car
                if (l == playerLane && (r == 15 || r == 16)) {
                    bool blinkHide = (invulnTimer > 0 && (invulnTimer % 4 < 2));
                    if (!blinkHide) {
                        std::string cCol = (nitroTimer > 0) ? UI::MAGENTA : car.colorCode;
                        if (r == 15) cell = cCol + UI::BOLD + " /▲\\ " + UI::RESET;
                        else         cell = cCol + UI::BOLD + "|" + car.badge + "|" + UI::RESET;
                    }
                } else {
                    // Check entities
                    for (const auto& e : entities) {
                        int er = static_cast<int>(std::round(e.y));
                        if (e.lane != l) continue;
                        if (e.type == ENT_TRAFFIC && (r == er || r == er + 1)) {
                            std::string sigL = (e.shiftDir == -1 && (tickCount % 4 < 2)) ? "<" : " ";
                            std::string sigR = (e.shiftDir ==  1 && (tickCount % 4 < 2)) ? ">" : " ";
                            if (r == er) cell = UI::RED + sigL + "[#]" + sigR + UI::RESET;
                            else         cell = UI::RED + " |T| " + UI::RESET;
                            break;
                        } else if (e.type == ENT_RIVAL && (r == er || r == er + 1)) {
                            if (r == er) cell = UI::YELLOW + UI::BOLD + " {R} " + UI::RESET;
                            else         cell = UI::YELLOW + UI::BOLD + " |▼| " + UI::RESET;
                            break;
                        } else if (e.type == ENT_BARRIER && r == er) {
                            cell = UI::BG_RED + UI::WHITE + UI::BOLD + " [X] " + UI::RESET;
                            break;
                        } else if (e.type == ENT_FUEL && r == er) {
                            cell = UI::GREEN + UI::BOLD + " [F] " + UI::RESET;
                            break;
                        } else if (e.type == ENT_NITRO && r == er) {
                            cell = UI::MAGENTA + UI::BOLD + " [N] " + UI::RESET;
                            break;
                        } else if (e.type == ENT_SHIELD && r == er) {
                            cell = UI::BLUE + UI::BOLD + " [S] " + UI::RESET;
                            break;
                        } else if (e.type == ENT_COIN && r == er) {
                            cell = UI::YELLOW + UI::BOLD + " [$] " + UI::RESET;
                            break;
                        }
                    }
                }
                rowStr += cell;
                if (l < lvl.lanes - 1) {
                    rowStr += UI::GRAY + (dashVisible ? "│" : " ") + UI::RESET;
                }
            }
            rowStr += UI::CYAN + "║" + UI::RESET;
            trackLines[r] = rowStr;
        }

        // Right Column: Live Telemetry HUD (Always 42 visible chars wide)
        int trackVisW = 2 + lvl.lanes * 5 + (lvl.lanes - 1);
        int hudW = 76 - trackVisW - 2; // Fit comfortably inside 78 cols
        std::vector<std::string> hud(TRACK_ROWS);

        std::string shieldHearts;
        for (int i = 0; i < maxShields; ++i) {
            shieldHearts += (i < shields) ? (UI::RED + "■ " + UI::RESET) : (UI::GRAY + "□ " + UI::RESET);
        }

        std::string variantTag = (variant == VARIANT_SUDDEN_DEATH) ? (UI::RED + "SUDDEN DEATH 2x" + UI::RESET) : (UI::GREEN + "STANDARD 1x" + UI::RESET);
        int barW = std::max(10, hudW - 18);

        hud[0]  = UI::YELLOW + UI::BOLD + " DRIVER : " + UI::WHITE + user.userId + UI::RESET;
        hud[1]  = UI::CYAN + " LEVEL  : " + UI::WHITE + std::to_string(lvl.id) + " - " + lvl.name + UI::RESET;
        hud[2]  = UI::CYAN + " MODE   : " + variantTag;
        hud[3]  = UI::GRAY + std::string(hudW, '-');
        hud[4]  = UI::WHITE + " DIST   : " + UI::makeBar(distance / lvl.targetDistance, barW, UI::CYAN)
                  + " " + std::to_string(static_cast<int>(distance)) + "/" + std::to_string(lvl.targetDistance) + "m";
        hud[5]  = UI::WHITE + " SPEED  : " + (nitroTimer > 0 ? UI::MAGENTA : UI::YELLOW)
                  + std::to_string(static_cast<int>(effectiveSpeed)) + " km/h"
                  + (nitroTimer > 0 ? " [NITRO!]" : "") + UI::RESET;
        hud[6]  = UI::WHITE + " FUEL   : " + UI::makeBar(fuel / 100.0, barW, (fuel < 25.0 ? UI::RED : UI::GREEN))
                  + " " + std::to_string(static_cast<int>(fuel)) + "%";
        hud[7]  = UI::WHITE + " NITRO  : " + UI::makeBar(nitroCharge / 100.0, barW, UI::MAGENTA)
                  + (nitroCharge >= 100.0 ? (UI::MAGENTA + " READY!" + UI::RESET) : (" " + std::to_string(static_cast<int>(nitroCharge)) + "%"));
        hud[8]  = UI::WHITE + " SHIELD : " + shieldHearts;
        hud[9]  = UI::GRAY + std::string(hudW, '-');
        hud[10] = UI::YELLOW + " SCORE  : " + UI::WHITE + std::to_string(baseScore)
                  + UI::YELLOW + "   COINS: " + std::to_string(coinsPicked) + UI::RESET;
        hud[11] = UI::GREEN + " CLEAN OVERTAKES: " + UI::WHITE + std::to_string(overtakes)
                  + UI::RED + "   HITS: " + std::to_string(collisions) + UI::RESET;
        hud[12] = UI::GRAY + std::string(hudW, '-');
        hud[13] = UI::CYAN + " INTERNAL GOALS:" + UI::RESET;
        hud[14] = std::string("  ") + (chal.zeroContact ? (collisions == 0 ? UI::GREEN + "[OK] Zero-Hit" : UI::RED + "[X] Zero-Hit") : UI::GRAY + "[ ] Zero-Hit") + UI::RESET;
        hud[15] = std::string("  ") + (chal.noNitro ? (!usedNitro ? UI::GREEN + "[OK] No-Nitro" : UI::RED + "[X] No-Nitro") : UI::GRAY + "[ ] No-Nitro") + UI::RESET;
        hud[16] = std::string("  ") + (chal.hyperMiler ? (fuel >= 35.0 ? UI::GREEN + "[OK] >=35% Fuel" : UI::YELLOW + "[!] <35% Fuel") : UI::GRAY + "[ ] Hyper-Miler") + UI::RESET;

        if (user.timeLimitMin > 0) {
            auto secUsed = std::chrono::duration_cast<std::chrono::seconds>(frameStart - sessionStart).count();
            long long secLeft = std::max(0LL, static_cast<long long>(user.timeLimitMin) * 60LL - secUsed);
            hud[17] = UI::RED + " REG TIMER: " + std::to_string(secLeft / 60) + "m " + std::to_string(secLeft % 60) + "s left" + UI::RESET;
        } else {
            hud[17] = UI::GRAY + " [A/D] Steer [W/S] Gas/Brake [SPACE] Nitro [P] Pause" + UI::RESET;
        }

        // Compose Single Buffer to prevent flicker
        std::ostringstream frame;
        frame << "\033[H";
        frame << UI::CYAN << UI::BOLD << "╔" << std::string(trackVisW - 2, '═') << "╦" << std::string(hudW, '═') << "╗\n" << UI::RESET;
        for (int r = 0; r < TRACK_ROWS; ++r) {
            frame << trackLines[r] << UI::padRight(hud[r], hudW) << UI::CYAN << UI::BOLD << "║\n" << UI::RESET;
        }
        frame << UI::CYAN << UI::BOLD << "╚" << std::string(trackVisW - 2, '═') << "╩" << std::string(hudW, '═') << "╝\n" << UI::RESET;

        std::string ticker = (eventTimer > 0) ? eventBanner : "Maintain lane discipline. Watch for [F] Fuel & [S] Shields.";
        frame << " " << UI::YELLOW << UI::padRight(ticker, 75) << UI::RESET << "\n";

        std::cout << frame.str() << std::flush;

        // Sleep remainder of 50ms tick (20 FPS)
        auto frameEnd = std::chrono::steady_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(frameEnd - frameStart).count();
        if (elapsedMs < 50) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50 - elapsedMs));
        }
    }

    res.elapsedSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - raceStart).count();
    res.collisions = collisions;
    res.nitroUsed = usedNitro;
    res.fuelRemaining = fuel;

    // Final Scoring Calculation
    double mult = (variant == VARIANT_SUDDEN_DEATH) ? 2.0 : 1.0;
    if (res.victory) {
        baseScore += 500 * lvl.id; // Level completion bonus
        if (collisions == 0) baseScore += 300; // Social Clean-Drive bonus
        if (chal.zeroContact && collisions == 0) { mult += 0.50; ++res.challengesCleared; }
        if (chal.noNitro && !usedNitro)          { mult += 0.30; ++res.challengesCleared; }
        if (chal.hyperMiler && fuel >= 35.0)     { mult += 0.25; ++res.challengesCleared; }
    }
    res.finalScore = static_cast<long long>(baseScore * mult);
    res.coinsEarned = coinsPicked + (res.victory ? (100 * lvl.id + res.challengesCleared * 75) : 15);
    return res;
}

// ----------------------------------------------------------------------------
// 6. MENUS: GARAGE, LEADERBOARD, EXTERNAL REGULATION & AUTHENTICATION
// ----------------------------------------------------------------------------

void showGarage(UserProfile& user, Database& db) {
    int sel = user.carIndex;
    while (true) {
        UI::clearScreen();
        UI::drawBanner("GARAGE & VEHICLE CUSTOMIZATION (INTERNAL RULES)");
        std::cout << "\n  Available Coins: " << UI::YELLOW << UI::BOLD << user.coins << " $" << UI::RESET << "\n\n";

        for (size_t i = 0; i < GARAGE_CARS.size(); ++i) {
            const auto& c = GARAGE_CARS[i];
            bool owned = ((user.unlockedMask & (1 << i)) != 0);
            bool equipped = (user.carIndex == static_cast<int>(i));
            std::string ptr = (sel == static_cast<int>(i)) ? (UI::YELLOW + " -> " + UI::RESET) : "    ";

            std::cout << ptr << c.colorCode << UI::BOLD << UI::padRight(c.name + " [" + c.badge + "]", 22) << UI::RESET;
            std::cout << " | Shield Bonus: +" << c.maxShieldBonus
                      << " | Fuel Burn: " << static_cast<int>(c.fuelEfficiency * 100) << "% | ";
            if (equipped) {
                std::cout << UI::GREEN << "[EQUIPPED]" << UI::RESET;
            } else if (owned) {
                std::cout << UI::CYAN << "[OWNED - Enter to Equip]" << UI::RESET;
            } else {
                std::cout << UI::YELLOW << "[LOCKED - " << c.unlockCost << " $]" << UI::RESET;
            }
            std::cout << "\n\n";
        }

        std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
        std::cout << "  [W/S or Up/Down] Select   [Enter] Equip / Buy   [ESC] Back\n" << std::flush;

        int k = UI::waitKey();
        if (k == KEY_UP || k == 'w' || k == 'W') sel = (sel + static_cast<int>(GARAGE_CARS.size()) - 1) % static_cast<int>(GARAGE_CARS.size());
        else if (k == KEY_DOWN || k == 's' || k == 'S') sel = (sel + 1) % static_cast<int>(GARAGE_CARS.size());
        else if (k == KEY_ESC) break;
        else if (k == KEY_ENTER) {
            bool owned = ((user.unlockedMask & (1 << sel)) != 0);
            if (owned) {
                user.carIndex = sel;
                db.save();
            } else if (user.coins >= GARAGE_CARS[sel].unlockCost) {
                user.coins -= GARAGE_CARS[sel].unlockCost;
                user.unlockedMask |= (1 << sel);
                user.carIndex = sel;
                db.save();
            }
        }
    }
}

void showLeaderboard(const Database& db, const std::string& currentId) {
    UI::clearScreen();
    UI::drawBanner("HALL OF FAME — SOCIAL & INTEGRITY LEADERBOARD");
    std::vector<UserProfile> ranked;
    for (const auto& u : db.users) {
        if (!u.tampered) ranked.push_back(u);
    }
    std::sort(ranked.begin(), ranked.end(), [](const UserProfile& a, const UserProfile& b) {
        if (a.highScore != b.highScore) return a.highScore > b.highScore;
        return a.cleanRaces > b.cleanRaces;
    });

    std::cout << "\n  " << UI::CYAN << UI::padRight("RANK", 6) << UI::padRight("DRIVER ID", 18)
              << UI::padRight("HIGH SCORE", 13) << UI::padRight("LVL", 6)
              << UI::padRight("CLEAN", 8) << UI::padRight("DNF", 6) << "FAIRNESS\n" << UI::RESET;
    std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";

    if (ranked.empty()) {
        std::cout << "  No verified drivers on the leaderboard yet.\n";
    } else {
        int showCount = std::min(12, static_cast<int>(ranked.size()));
        for (int i = 0; i < showCount; ++i) {
            const auto& u = ranked[i];
            std::string rowCol = (u.userId == currentId) ? (UI::YELLOW + UI::BOLD) : UI::WHITE;
            int fairPct = (u.totalRaces > 0) ? (100 * (u.totalRaces - u.dnfCount) / u.totalRaces) : 100;
            std::cout << "  " << rowCol
                      << UI::padRight("#" + std::to_string(i + 1), 6)
                      << UI::padRight(u.userId, 18)
                      << UI::padRight(std::to_string(u.highScore), 13)
                      << UI::padRight(std::to_string(u.unlockedLevel), 6)
                      << UI::padRight(std::to_string(u.cleanRaces), 8)
                      << UI::padRight(std::to_string(u.dnfCount), 6)
                      << fairPct << "%" << UI::RESET << "\n";
        }
    }
    std::cout << "\n  " << UI::GRAY << "* Accounts flagged for external file tampering are excluded automatically.\n" << UI::RESET;
    std::cout << "  Press any key to return..." << std::flush;
    UI::waitKey();
}

void showExternalRegulationMenu(UserProfile& user, Database& db) {
    while (true) {
        UI::clearScreen();
        UI::drawBanner("EXTERNAL REGULATION & ACCOUNT INTEGRITY");
        std::cout << "\n  Driver ID          : " << UI::WHITE << user.userId << UI::RESET << "\n";
        std::cout << "  EULA Consent       : " << UI::GREEN << "ACCEPTED (Informed Consent Verified)" << UI::RESET << "\n";
        std::cout << "  Anti-Cheat Status  : "
                  << (user.tampered ? (UI::RED + "TAMPERED (Save file modified externally! Ranked disabled)")
                                    : (UI::GREEN + "VERIFIED (Checksum Valid)")) << UI::RESET << "\n";
        std::cout << "  Parental Egg-Timer : " << UI::YELLOW
                  << (user.timeLimitMin == 0 ? "Unlimited" : (std::to_string(user.timeLimitMin) + " Minutes/Session"))
                  << UI::RESET << "\n\n";
        std::cout << "  ──────────────────────────────────────────────────────────────────────────\n";
        std::cout << "  [1] Set Screen-Time Limit: Unlimited\n";
        std::cout << "  [2] Set Screen-Time Limit: 10 Minutes (Strict Parental Control)\n";
        std::cout << "  [3] Set Screen-Time Limit: 20 Minutes\n";
        std::cout << "  [4] View Full EULA & Terms of Play\n";
        std::cout << "  [ESC] Return to Main Menu\n\n" << std::flush;

        int k = UI::waitKey();
        if (k == '1') { user.timeLimitMin = 0; db.save(); }
        else if (k == '2') { user.timeLimitMin = 10; db.save(); }
        else if (k == '3') { user.timeLimitMin = 20; db.save(); }
        else if (k == '4') {
            UI::clearScreen();
            UI::drawBanner("EULA & INFORMED CONSENT (EXTERNAL REGULATION)");
            std::cout << "\n  1. CONSENT TO RULES: Entering the track constitutes agreement to obey\n";
            std::cout << "     all Formal, Social, and Material rules of Apex Velocity.\n";
            std::cout << "  2. ANTI-CHEAT POLICY: Modifying 'apex_users.db' outside the application\n";
            std::cout << "     is detected via cryptographic checksum and forfeits Leaderboard rank.\n";
            std::cout << "  3. WELL-BEING: Parental Screen-Time limits take precedence over active play.\n\n";
            std::cout << "  Press any key to continue..." << std::flush;
            UI::waitKey();
        } else if (k == KEY_ESC) {
            break;
        }
    }
}

bool showAuthScreen(Database& db, int& loggedInIndex) {
    while (true) {
        UI::clearScreen();
        UI::drawBanner("DRIVER AUTHENTICATION PORTAL");
        std::cout << "\n  Welcome to " << UI::YELLOW << UI::BOLD << "APEX VELOCITY" << UI::RESET
                  << " — Professional Rule-Driven C++ Racing.\n";
        std::cout << "  Sign in with your personal Driver ID & Password to track career levels.\n\n";
        std::cout << "  " << UI::CYAN << "[1]" << UI::RESET << " Login with Existing Driver ID & Password\n";
        std::cout << "  " << UI::GREEN << "[2]" << UI::RESET << " Register New Driver Account (EULA Required)\n";
        std::cout << "  " << UI::YELLOW << "[3]" << UI::RESET << " Read Official Rulebook First\n";
        std::cout << "  " << UI::RED << "[ESC]" << UI::RESET << " Exit Game\n\n";
        std::cout << "  Select option: " << std::flush;

        int k = UI::waitKey();
        if (k == KEY_ESC) return false;
        if (k == '3') {
            showRulebook();
            continue;
        }
        if (k == '1') {
            UI::clearScreen();
            UI::drawBanner("DRIVER LOGIN (ESC TO CANCEL)");
            std::cout << "\n";
            std::string id, pw;
            if (!UI::promptLine("Driver ID (alphanumeric):", id, false, 16, true)) continue;
            if (!UI::promptLine("Password               :", pw, true, 20, false)) continue;

            int idx = db.findIndex(id);
            if (idx >= 0 && db.users[idx].passHash == hashPassword(id, pw)) {
                loggedInIndex = idx;
                return true;
            }
            std::cout << "\n  " << UI::RED << "Invalid Driver ID or Password! Press any key..." << UI::RESET << std::flush;
            UI::waitKey();
        } else if (k == '2') {
            UI::clearScreen();
            UI::drawBanner("NEW DRIVER REGISTRATION — EULA CONSENT");
            std::cout << "\n  " << UI::YELLOW << "EXTERNAL REGULATION NOTICE (Terms of Play):\n" << UI::RESET;
            std::cout << "  * Your Driver ID & Password are stored locally using salted hashing.\n";
            std::cout << "  * Altering save files manually triggers an Integrity Anti-Cheat flag.\n";
            std::cout << "  * Optional Screen-Time limits can be configured in External Settings.\n\n";
            std::cout << "  Do you accept these terms and consent to play? [Y/N]: " << std::flush;
            int ack = UI::waitKey();
            if (ack != 'y' && ack != 'Y') continue;

            std::cout << "\n\n";
            std::string id, pw, ageStr;
            if (!UI::promptLine("Choose Driver ID (3-16 chars):", id, false, 16, true)) continue;
            if (id.size() < 3) {
                std::cout << "\n  " << UI::RED << "Driver ID must be at least 3 characters! Press any key..." << UI::RESET << std::flush;
                UI::waitKey();
                continue;
            }
            if (db.findIndex(id) >= 0) {
                std::cout << "\n  " << UI::RED << "That Driver ID is already taken! Press any key..." << UI::RESET << std::flush;
                UI::waitKey();
                continue;
            }
            if (!UI::promptLine("Choose Password (4-20 chars) :", pw, true, 20, false)) continue;
            if (pw.size() < 4) {
                std::cout << "\n  " << UI::RED << "Password must be at least 4 characters! Press any key..." << UI::RESET << std::flush;
                UI::waitKey();
                continue;
            }
            if (!UI::promptLine("Driver Age (8+ recommended)  :", ageStr, false, 3, false)) continue;

            UserProfile u;
            u.userId = id;
            u.passHash = hashPassword(id, pw);
            u.eulaAccepted = true;
            // Enforce default 30-min gentle parental limit if age < 13
            try {
                if (!ageStr.empty() && std::stoi(ageStr) < 13) u.timeLimitMin = 30;
            } catch (...) {}

            db.users.push_back(u);
            db.save();
            loggedInIndex = static_cast<int>(db.users.size()) - 1;
            std::cout << "\n  " << UI::GREEN << "Account created! Welcome, " << id << "! Press any key..." << UI::RESET << std::flush;
            UI::waitKey();
            return true;
        }
    }
}

void preRaceSetupAndRun(UserProfile& user, Database& db, std::chrono::steady_clock::time_point sessionStart) {
    int selectedLevel = user.unlockedLevel;
    GameVariant variant = VARIANT_STANDARD;
    InternalChallenge chal;

    while (true) {
        UI::clearScreen();
        UI::drawBanner("PREPARATION — LEVEL, VARIANT & INTERNAL RULES");
        std::cout << "\n  " << UI::CYAN << "1. SELECT TRACK LEVEL (Unlocked: 1-" << user.unlockedLevel << "/5):\n" << UI::RESET;
        for (const auto& l : LEVELS) {
            bool locked = (l.id > user.unlockedLevel);
            std::string mark = (selectedLevel == l.id) ? (UI::YELLOW + " -> " + UI::RESET) : "    ";
            std::cout << mark << (locked ? UI::GRAY : UI::WHITE)
                      << "L" << l.id << ": " << UI::padRight(l.name, 19)
                      << " (" << l.lanes << " Lanes, " << l.targetDistance << "m) "
                      << (locked ? "[LOCKED]" : ("[" + l.theme + "]")) << UI::RESET << "\n";
        }

        std::cout << "\n  " << UI::MAGENTA << "2. SELECT GAME VARIANT [V to toggle] (Limited to 2 per Rulebook):\n" << UI::RESET;
        std::cout << "     " << (variant == VARIANT_STANDARD
            ? (UI::GREEN + "● STANDARD PRO (3+ Shields, 1.0x Score)" + UI::RESET)
            : (UI::RED + "● SUDDEN DEATH APEX (1 Shield only, 2.0x Score)" + UI::RESET)) << "\n";

        std::cout << "\n  " << UI::YELLOW << "3. INTERNAL CHALLENGE CONTRACTS [1 / 2 / 3 to toggle]:\n" << UI::RESET;
        std::cout << "     [1] " << (chal.zeroContact ? UI::GREEN + "[ON ]" : UI::GRAY + "[OFF]") << UI::RESET << " Zero-Contact Pacifist (+50% Score)\n";
        std::cout << "     [2] " << (chal.noNitro     ? UI::GREEN + "[ON ]" : UI::GRAY + "[OFF]") << UI::RESET << " No-Nitro Purist       (+30% Score)\n";
        std::cout << "     [3] " << (chal.hyperMiler  ? UI::GREEN + "[ON ]" : UI::GRAY + "[OFF]") << UI::RESET << " Hyper-Miler (>=35% Fuel)(+25% Score)\n";

        std::cout << "\n  ──────────────────────────────────────────────────────────────────────────\n";
        std::cout << "  [W/S] Select Level   [V] Variant   [1-3] Challenges   [ENTER] START   [ESC] Back\n" << std::flush;

        int k = UI::waitKey();
        if (k == KEY_ESC) return;
        if (k == KEY_UP || k == 'w' || k == 'W') {
            if (selectedLevel > 1) --selectedLevel;
        } else if (k == KEY_DOWN || k == 's' || k == 'S') {
            if (selectedLevel < user.unlockedLevel) ++selectedLevel;
        } else if (k == 'v' || k == 'V') {
            variant = (variant == VARIANT_STANDARD) ? VARIANT_SUDDEN_DEATH : VARIANT_STANDARD;
        } else if (k == '1') {
            chal.zeroContact = !chal.zeroContact;
        } else if (k == '2') {
            chal.noNitro = !chal.noNitro;
        } else if (k == '3') {
            chal.hyperMiler = !chal.hyperMiler;
        } else if (k == KEY_ENTER) {
            // Check session timer before launching
            if (user.timeLimitMin > 0) {
                auto elapsedMin = std::chrono::duration_cast<std::chrono::minutes>(std::chrono::steady_clock::now() - sessionStart).count();
                if (elapsedMin >= user.timeLimitMin) {
                    UI::clearScreen();
                    UI::drawBanner("EXTERNAL REGULATION — TIME LIMIT REACHED");
                    std::cout << "\n  " << UI::RED << "Your configured session timer (" << user.timeLimitMin
                              << " min) has expired.\n  Take a break before starting another race!\n\n" << UI::RESET;
                    std::cout << "  Press any key to return..." << std::flush;
                    UI::waitKey();
                    return;
                }
            }

            RaceResult res = runRace(LEVELS[selectedLevel - 1], user, variant, chal, sessionStart);

            // Update Persistent Career Profile
            ++user.totalRaces;
            user.coins += res.coinsEarned;
            if (res.aborted) {
                ++user.dnfCount;
            } else if (res.victory) {
                if (res.collisions == 0) ++user.cleanRaces;
                if (selectedLevel == user.unlockedLevel && user.unlockedLevel < 5) {
                    ++user.unlockedLevel;
                }
                if (!user.tampered && res.finalScore > user.highScore) {
                    user.highScore = res.finalScore;
                }
            }
            db.save();

            // Post-Race Results Screen
            UI::clearScreen();
            UI::drawBanner(res.victory ? "CHECKERED FLAG — VICTORY!" : "RACE ENDED — RESULT SUMMARY");
            std::cout << "\n  Outcome            : " << (res.victory ? UI::GREEN : UI::RED) << UI::BOLD << res.reason << UI::RESET << "\n";
            std::cout << "  Level              : L" << selectedLevel << " - " << LEVELS[selectedLevel - 1].name << "\n";
            std::cout << "  Race Time          : " << std::fixed << std::setprecision(1) << res.elapsedSec << " seconds\n";
            std::cout << "  Collisions         : " << res.collisions << (res.collisions == 0 ? (UI::GREEN + " (CLEAN DRIVER!)") : "") << UI::RESET << "\n";
            std::cout << "  Fuel Remaining     : " << static_cast<int>(res.fuelRemaining) << "%\n";
            std::cout << "  Challenges Cleared : " << res.challengesCleared << "\n";
            std::cout << "  Final Score        : " << UI::YELLOW << UI::BOLD << res.finalScore << UI::RESET
                      << (user.tampered ? (UI::RED + " (Unranked - Tampered Account)") : "") << "\n";
            std::cout << "  Coins Earned       : " << UI::YELLOW << "+" << res.coinsEarned << " $" << UI::RESET << "\n\n";
            std::cout << "  Press any key to continue..." << std::flush;
            UI::waitKey();
            return;
        }
    }
}

// ----------------------------------------------------------------------------
// 7. MAIN APPLICATION CONTROLLER
// ----------------------------------------------------------------------------

int main() {
    UI::initTerminal();
    Database db;
    db.load();

    while (true) {
        int userIdx = -1;
        if (!showAuthScreen(db, userIdx)) break;

        auto sessionStart = std::chrono::steady_clock::now();
        bool loggedIn = true;

        while (loggedIn) {
            UserProfile& user = db.users[userIdx];
            UI::clearScreen();
            UI::drawBanner("MAIN COMMAND DASHBOARD");

            std::cout << "\n  Driver: " << UI::YELLOW << UI::BOLD << user.userId << UI::RESET
                      << "  |  Car: " << GARAGE_CARS[user.carIndex].colorCode << GARAGE_CARS[user.carIndex].name << UI::RESET
                      << "  |  Level: " << UI::CYAN << user.unlockedLevel << "/5" << UI::RESET
                      << "  |  Coins: " << UI::YELLOW << user.coins << "$" << UI::RESET << "\n";
            std::cout << "  High Score: " << UI::GREEN << user.highScore << UI::RESET
                      << "  |  Clean Races: " << user.cleanRaces
                      << "  |  Integrity: " << (user.tampered ? (UI::RED + "TAMPERED") : (UI::GREEN + "VERIFIED")) << UI::RESET << "\n";
            std::cout << "  ──────────────────────────────────────────────────────────────────────────\n\n";

            std::cout << "    " << UI::GREEN  << UI::BOLD << "[1]" << UI::RESET << " Start Race (Select Level, Variant & Internal Challenges)\n";
            std::cout << "    " << UI::CYAN   << UI::BOLD << "[2]" << UI::RESET << " Official Rulebook (9-Section Standard + 5 Rule Categories)\n";
            std::cout << "    " << UI::YELLOW << UI::BOLD << "[3]" << UI::RESET << " Garage & Car Customization\n";
            std::cout << "    " << UI::BLUE   << UI::BOLD << "[4]" << UI::RESET << " Hall of Fame Leaderboard (Social Rules)\n";
            std::cout << "    " << UI::MAGENTA<< UI::BOLD << "[5]" << UI::RESET << " External Regulation (Screen-Time Timer, EULA & Anti-Cheat)\n";
            std::cout << "    " << UI::RED    << UI::BOLD << "[6]" << UI::RESET << " Logout (Switch Driver ID)\n";
            std::cout << "    " << UI::GRAY   << UI::BOLD << "[ESC]" << UI::RESET << " Quit Game\n\n";
            std::cout << "  Select option: " << std::flush;

            int k = UI::waitKey();
            if (k == '1') {
                preRaceSetupAndRun(user, db, sessionStart);
            } else if (k == '2') {
                showRulebook();
            } else if (k == '3') {
                showGarage(user, db);
            } else if (k == '4') {
                showLeaderboard(db, user.userId);
            } else if (k == '5') {
                showExternalRegulationMenu(user, db);
            } else if (k == '6') {
                loggedIn = false;
            } else if (k == KEY_ESC) {
                UI::restoreTerminal();
                return 0;
            }
        }
    }

    UI::restoreTerminal();
    return 0;
}