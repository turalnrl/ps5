// Merhele 1: tam ekran tetbiq, stikle hereket eden kursor
#include <SDL2/SDL.h>

static void box(SDL_Surface *s, int x, int y, int w, int h, int r, int g, int b) {
  SDL_Rect q = {x, y, w, h};
  SDL_FillRect(s, &q, SDL_MapRGB(s->format, r, g, b));
}

/* 5x7 herfler: BRAUZER */
static void title(SDL_Surface *s, int x, int y, int k) {
  static const char *f[7][7] = {
    {"11110","10001","10001","11110","10001","10001","11110"}, /* B */
    {"11110","10001","10001","11110","10100","10010","10001"}, /* R */
    {"01110","10001","10001","11111","10001","10001","10001"}, /* A */
    {"10001","10001","10001","10001","10001","10001","01110"}, /* U */
    {"11111","00001","00010","00100","01000","10000","11111"}, /* Z */
    {"11111","10000","10000","11110","10000","10000","11111"}, /* E */
    {"11110","10001","10001","11110","10100","10010","10001"}};/* R */
  for (int c = 0; c < 7; c++)
    for (int j = 0; j < 7; j++)
      for (int i = 0; i < 5; i++)
        if (f[c][j][i] == '1') box(s, x + (c * 6 + i) * k, y + j * k, k, k, 108, 204, 255);
}

int main(void) {
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK)) for (;;) SDL_Delay(100);
  SDL_Window *win = SDL_CreateWindow("brauzer", 0, 0, 1920, 1080, 0);
  if (!win) for (;;) SDL_Delay(100);
  SDL_Surface *s = SDL_GetWindowSurface(win);
  SDL_Joystick *pad = SDL_JoystickOpen(0);
  float x = 960, y = 540;
  for (;;) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {}
    if (pad) {
      int ax = SDL_JoystickGetAxis(pad, 0), ay = SDL_JoystickGetAxis(pad, 1);
      if (abs(ax) > 6000) x += ax / 2500.0f;
      if (abs(ay) > 6000) y += ay / 2500.0f;
    }
    if (x < 0) x = 0; if (x > 1900) x = 1900;
    if (y < 0) y = 0; if (y > 1060) y = 1060;
    box(s, 0, 0, 1920, 1080, 15, 20, 32);
    box(s, 160, 80, 1600, 90, 34, 43, 64);  /* unvan xanasi */
    title(s, 550, 400, 20);
    box(s, (int)x, (int)y, 20, 20, 255, 204, 51); /* kursor */
    SDL_UpdateWindowSurface(win);
    SDL_Delay(16);
  }
}
