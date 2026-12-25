// El monitor de la placa en una ventana: compila el mismo .ino (ver monitor_claude_pc/correr.sh).
#include <Arduino.h>
#include "../monitor_claude_esp32/monitor_claude_esp32.ino"
#include <SDL.h>
int main(int, char**) {
    setvbuf(stdout, nullptr, _IOFBF, 1 << 18);
    if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_Window* v = SDL_CreateWindow("Monitor de Claude (igual que la placa)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720, SDL_WINDOW_RESIZABLE);
    SDL_Renderer* r = SDL_CreateRenderer(v, -1, 0); SDL_RenderSetLogicalSize(r, 320, 240);
    SDL_Texture* t = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, 320, 240);
    std::thread([] { int c; while ((c = getchar()) != EOF) { std::lock_guard<std::mutex> g(Serial.m); Serial.e.push_back(c); } }).detach();
    setup();
    for (bool sigue = true; sigue;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) sigue = false;
            else if (e.type == SDL_MOUSEBUTTONDOWN) raton = constrain(e.button.y, 0, 239) * 320 + constrain(e.button.x, 0, 319);
            else if (e.type == SDL_MOUSEMOTION && raton >= 0) raton = constrain(e.motion.y, 0, 239) * 320 + constrain(e.motion.x, 0, 319);
            else if (e.type == SDL_MOUSEBUTTONUP) raton = -1;
            else if (e.type == SDL_WINDOWEVENT) tft.cambio = true;
        }
        loop(); SDL_Delay(4);
        if (tft.cambio.exchange(false)) { { std::lock_guard<std::mutex> g(tft.m); SDL_UpdateTexture(t, nullptr, tft.px, 640); } SDL_RenderClear(r); SDL_RenderCopy(r, t, nullptr, nullptr); SDL_RenderPresent(r); }
    }
    fflush(stdout); _exit(0);
}
