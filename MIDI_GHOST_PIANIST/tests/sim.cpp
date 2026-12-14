// Runs ghost_core.h on a computer, for the tests.
//   sim SONG.bin MODE < commands
// Commands, one per line:
//   <ms> in <hex bytes...>   bytes arriving from the keyboard at time ms
//   <ms> tick                let time pass (trigger-mode notes end)
//   <ms> mode <n>            flip the switches
//   <ms> restart             restart button
// Prints every byte the box sends as "<ms> <hex>".
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../firmware/ghost_pianist/ghost_core.h"

static unsigned long g_now = 0;
static void sendByte(uint8_t b) { std::printf("%lu %02X\n", g_now, b); }

int main(int argc, char **argv) {
  if (argc < 3) return 2;
  FILE *f = std::fopen(argv[1], "rb");
  if (!f) return 2;
  static std::vector<uint8_t> song;
  int c;
  while ((c = std::fgetc(f)) != EOF) song.push_back((uint8_t)c);
  std::fclose(f);
  ghostBegin(song.data(), sendByte, (uint8_t)std::atoi(argv[2]));

  char line[512];
  while (std::fgets(line, sizeof line, stdin)) {
    char *tok = std::strtok(line, " \t\r\n");
    if (!tok) continue;
    g_now = std::strtoul(tok, nullptr, 10);
    ghostTick(g_now);
    char *cmd = std::strtok(nullptr, " \t\r\n");
    if (!cmd) continue;
    if (!std::strcmp(cmd, "in")) {
      while ((tok = std::strtok(nullptr, " \t\r\n")))
        ghostInputByte((uint8_t)std::strtoul(tok, nullptr, 16), g_now);
    } else if (!std::strcmp(cmd, "mode")) {
      ghostSetMode((uint8_t)std::atoi(std::strtok(nullptr, " \t\r\n")));
    } else if (!std::strcmp(cmd, "restart")) {
      ghostRestart();
    }
  }
  return 0;
}
