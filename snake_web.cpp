// Desert Snake (graphical) - pure C++17 + SDL2.
// The same source builds as a desktop app and as a browser game (WebAssembly).
//
// Desktop:  g++ -std=c++17 -O2 snake_web.cpp -o snake_gui $(sdl2-config --cflags --libs)
// Browser:  emcc snake_web.cpp -std=c++17 -O2 -sUSE_SDL=2 -o index.html
//           python3 -m http.server 8000     then open http://localhost:8000
//
// Controls: arrow keys / WASD = move, Space or P = pause, R / Enter = restart.
// Touch / mouse: swipe to steer, tap to pause or restart.

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <random>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace {

constexpr int kW = 28, kH = 16, kCell = 24, kTop = 48;
constexpr int kWinW = kW * kCell, kWinH = kH * kCell + kTop;

enum class Dir { Up, Down, Left, Right };
struct Pos {
    int x, y;
    bool operator==(const Pos& o) const { return x == o.x && y == o.y; }
};

Pos step(Pos p, Dir d) {
    switch (d) {
        case Dir::Up: --p.y; break;
        case Dir::Down: ++p.y; break;
        case Dir::Left: --p.x; break;
        case Dir::Right: ++p.x; break;
    }
    return p;
}

bool opposite(Dir a, Dir b) {
    return (a == Dir::Up && b == Dir::Down) || (a == Dir::Down && b == Dir::Up) ||
           (a == Dir::Left && b == Dir::Right) || (a == Dir::Right && b == Dir::Left);
}

class Game {
public:
    Game() : rng_(std::random_device{}()) { reset(); }

    void reset() {
        snake_.clear();
        for (int i = 0; i < 3; ++i) snake_.push_back({kW / 2 - i, kH / 2});
        dir_ = Dir::Right;
        queued_.clear();
        eaten_ = 0;
        alive_ = true;
        placeFood();
    }

    void queueDirection(Dir d) {
        Dir last = queued_.empty() ? dir_ : queued_.back();
        if (d != last && !opposite(d, last) && queued_.size() < 2) queued_.push_back(d);
    }

    void tick() {
        if (!queued_.empty()) {
            dir_ = queued_.front();
            queued_.pop_front();
        }
        Pos next = step(snake_.front(), dir_);
        bool hitWall = next.x < 0 || next.x >= kW || next.y < 0 || next.y >= kH;
        bool growing = (next == food_);
        size_t limit = growing ? snake_.size() : snake_.size() - 1;  // tail frees up unless growing
        bool hitSelf = false;
        for (size_t i = 0; i < limit; ++i)
            if (snake_[i] == next) { hitSelf = true; break; }
        if (hitWall || hitSelf) { alive_ = false; return; }

        snake_.push_front(next);
        if (growing) {
            ++eaten_;
            if (snake_.size() >= static_cast<size_t>(kW * kH)) { alive_ = false; return; }
            placeFood();
        } else {
            snake_.pop_back();
        }
    }

    bool alive() const { return alive_; }
    int score() const { return eaten_ * 10; }
    Uint32 tickMs() const { return static_cast<Uint32>(std::max(55, 150 - eaten_ * 4)); }
    Dir dir() const { return dir_; }
    const std::deque<Pos>& snake() const { return snake_; }
    Pos food() const { return food_; }

private:
    void placeFood() {
        std::uniform_int_distribution<int> dx(0, kW - 1), dy(0, kH - 1);
        for (;;) {
            Pos p{dx(rng_), dy(rng_)};
            if (std::find(snake_.begin(), snake_.end(), p) == snake_.end()) { food_ = p; return; }
        }
    }

    std::deque<Pos> snake_;
    std::deque<Dir> queued_;
    Dir dir_ = Dir::Right;
    Pos food_{0, 0};
    int eaten_ = 0;
    bool alive_ = true;
    std::mt19937 rng_;
};

// ------------------------------------------------------------ tiny digit font --

const char* const kDigits[10] = {
    "111101101101111", "010110010010111", "111001111100111", "111001111001111",
    "101101111001001", "111100111001111", "111100111101111", "111001001001001",
    "111101111101111", "111101111001111"};

int numberWidth(int n, int px) { return static_cast<int>(std::to_string(n).size()) * 4 * px - px; }

void drawNumber(SDL_Renderer* r, int n, int x, int y, int px) {
    for (char c : std::to_string(n)) {
        const char* d = kDigits[c - '0'];
        for (int i = 0; i < 15; ++i) {
            if (d[i] == '1') {
                SDL_Rect q{x + (i % 3) * px, y + (i / 3) * px, px, px};
                SDL_RenderFillRect(r, &q);
            }
        }
        x += 4 * px;
    }
}

void fillRect(SDL_Renderer* r, int x, int y, int w, int h, Uint8 R, Uint8 G, Uint8 B, Uint8 A = 255) {
    SDL_SetRenderDrawColor(r, R, G, B, A);
    SDL_Rect q{x, y, w, h};
    SDL_RenderFillRect(r, &q);
}

// ------------------------------------------------------------------------ app --

enum class State { Playing, Paused, Over };

struct App {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    Game game;
    State state = State::Playing;
    int best = 0;
    bool running = true;
    Uint32 last = 0, acc = 0;

    bool swipeActive = false;
    float sx = 0, sy = 0;

    void restart() {
        game.reset();
        state = State::Playing;
        acc = 0;
    }

    void tap() {
        if (state == State::Over) restart();
        else state = (state == State::Playing) ? State::Paused : State::Playing;
    }

    void pointerDown(float x, float y) { swipeActive = true; sx = x; sy = y; }

    void pointerUp(float x, float y) {
        if (!swipeActive) return;
        swipeActive = false;
        float dx = x - sx, dy = y - sy;
        if (std::fabs(dx) < 24 && std::fabs(dy) < 24) { tap(); return; }
        if (std::fabs(dx) > std::fabs(dy)) game.queueDirection(dx > 0 ? Dir::Right : Dir::Left);
        else game.queueDirection(dy > 0 ? Dir::Down : Dir::Up);
    }

    void handle(const SDL_Event& e) {
        switch (e.type) {
            case SDL_QUIT: running = false; break;
            case SDL_KEYDOWN:
                switch (e.key.keysym.sym) {
                    case SDLK_UP: case SDLK_w: game.queueDirection(Dir::Up); break;
                    case SDLK_DOWN: case SDLK_s: game.queueDirection(Dir::Down); break;
                    case SDLK_LEFT: case SDLK_a: game.queueDirection(Dir::Left); break;
                    case SDLK_RIGHT: case SDLK_d: game.queueDirection(Dir::Right); break;
                    case SDLK_SPACE: case SDLK_p: tap(); break;
                    case SDLK_r: case SDLK_RETURN: if (state == State::Over) restart(); break;
                    default: break;
                }
                break;
            case SDL_FINGERDOWN: pointerDown(e.tfinger.x * kWinW, e.tfinger.y * kWinH); break;
            case SDL_FINGERUP: pointerUp(e.tfinger.x * kWinW, e.tfinger.y * kWinH); break;
            case SDL_MOUSEBUTTONDOWN:
                if (e.button.which != SDL_TOUCH_MOUSEID) pointerDown(static_cast<float>(e.button.x), static_cast<float>(e.button.y));
                break;
            case SDL_MOUSEBUTTONUP:
                if (e.button.which != SDL_TOUCH_MOUSEID) pointerUp(static_cast<float>(e.button.x), static_cast<float>(e.button.y));
                break;
            default: break;
        }
    }

    void update() {
        Uint32 now = SDL_GetTicks();
        Uint32 dt = std::min<Uint32>(now - last, 100);
        last = now;
        if (state != State::Playing) return;
        acc += dt;
        while (acc >= game.tickMs() && state == State::Playing) {
            acc -= game.tickMs();
            game.tick();
            if (!game.alive()) {
                state = State::Over;
                best = std::max(best, game.score());
            }
        }
    }

    void render() {
        SDL_Renderer* r = renderer;
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        fillRect(r, 0, 0, kWinW, kWinH, 28, 32, 56);

        for (int y = 0; y < kH; ++y)
            for (int x = 0; x < kW; ++x) {
                bool alt = (x + y) % 2 == 0;
                fillRect(r, x * kCell, kTop + y * kCell, kCell, kCell, alt ? 36 : 32, alt ? 41 : 36, alt ? 70 : 62);
            }

        Pos f = game.food();  // food: red apple with a green leaf
        fillRect(r, f.x * kCell + 4, kTop + f.y * kCell + 6, kCell - 8, kCell - 9, 214, 64, 54);
        fillRect(r, f.x * kCell + 11, kTop + f.y * kCell + 2, 6, 5, 90, 170, 80);

        const auto& s = game.snake();  // snake: darker towards the tail
        for (size_t i = s.size(); i-- > 0;) {
            int shade = static_cast<int>(std::max<size_t>(0, 40 - std::min<size_t>(i, 40)));
            Uint8 g = static_cast<Uint8>(120 + shade * 3);
            if (i == 0) fillRect(r, s[i].x * kCell + 1, kTop + s[i].y * kCell + 1, kCell - 2, kCell - 2, 120, 235, 120);
            else fillRect(r, s[i].x * kCell + 2, kTop + s[i].y * kCell + 2, kCell - 4, kCell - 4, 40, g, 70);
        }
        {  // eyes on the head
            int hx = s[0].x * kCell, hy = kTop + s[0].y * kCell;
            int e1x = hx + 6, e1y = hy + 6, e2x = hx + 15, e2y = hy + 6;
            switch (game.dir()) {
                case Dir::Down: e1y = e2y = hy + 14; break;
                case Dir::Left: e1x = e2x = hx + 5; e2y = hy + 14; break;
                case Dir::Right: e1x = e2x = hx + 15; e2y = hy + 14; break;
                default: break;
            }
            fillRect(r, e1x, e1y, 4, 4, 20, 24, 40);
            fillRect(r, e2x, e2y, 4, 4, 20, 24, 40);
        }

        // HUD: red square + score on the left, gold square + best on the right.
        fillRect(r, 12, 14, 20, 20, 214, 64, 54);
        SDL_SetRenderDrawColor(r, 246, 234, 210, 255);
        drawNumber(r, game.score(), 44, 14, 4);
        fillRect(r, kWinW - 12 - 20 - 12 - numberWidth(best, 4) - 20, 14, 20, 20, 230, 183, 104);
        SDL_SetRenderDrawColor(r, 246, 234, 210, 255);
        drawNumber(r, best, kWinW - 12 - numberWidth(best, 4), 14, 4);

        if (state == State::Over) {
            fillRect(r, 0, kTop, kWinW, kH * kCell, 0, 0, 0, 150);
            SDL_SetRenderDrawColor(r, 246, 234, 210, 255);
            int px = 10;
            drawNumber(r, game.score(), (kWinW - numberWidth(game.score(), px)) / 2, kTop + 110, px);
            SDL_SetRenderDrawColor(r, 230, 183, 104, 255);  // "play again" triangle
            int cx = kWinW / 2, top = kTop + 230;
            for (int row = 0; row < 40; ++row) {
                int w = (row < 20 ? row : 39 - row) * 2;
                SDL_RenderDrawLine(r, cx - 16, top + row, cx - 16 + w, top + row);
            }
        } else if (state == State::Paused) {
            fillRect(r, 0, kTop, kWinW, kH * kCell, 0, 0, 0, 110);
            fillRect(r, kWinW / 2 - 24, kTop + kH * kCell / 2 - 28, 16, 56, 246, 234, 210);
            fillRect(r, kWinW / 2 + 8, kTop + kH * kCell / 2 - 28, 16, 56, 246, 234, 210);
        }
        SDL_RenderPresent(r);
    }
};

App g_app;

void frame() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) g_app.handle(e);
    g_app.update();
    g_app.render();
}

}  // namespace

int main(int, char**) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
    g_app.window = SDL_CreateWindow("Desert Snake", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                    kWinW, kWinH, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (!g_app.window) return 1;
    g_app.renderer = SDL_CreateRenderer(g_app.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_app.renderer) return 1;
    SDL_RenderSetLogicalSize(g_app.renderer, kWinW, kWinH);
    g_app.last = SDL_GetTicks();

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(frame, 0, 1);  // browser drives the loop (requestAnimationFrame)
#else
    while (g_app.running) {
        frame();
        SDL_Delay(4);
    }
    SDL_DestroyRenderer(g_app.renderer);
    SDL_DestroyWindow(g_app.window);
    SDL_Quit();
#endif
    return 0;
}
