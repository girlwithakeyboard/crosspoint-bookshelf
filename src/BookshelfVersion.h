#pragma once

// The CrossPoint Bookshelf release this firmware is (GitHub tag "v" + this).
// Bump it with every release so the update check can tell what is newer.
#define BOOKSHELF_VERSION "1.8"
// Where updates come from: the latest GitHub release of this repo, asset below.
#define BOOKSHELF_RELEASES_URL "https://api.github.com/repos/girlwithakeyboard/crosspoint-bookshelf/releases/latest"
// Each release carries crosspoint-bookshelf-<board>.bin (eego_a4, x4pro, picco, metalio_eink4, x3-x4).

#include <cstdio>

// True when a release version ("v1.4", "1.4" or "1.4.1") is newer than this build.
inline bool bookshelfIsNewer(const char* version) {
  if (!version || !*version) return false;
  const auto parse = [](const char* v, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    if (*v == 'v' || *v == 'V') ++v;
    sscanf(v, "%d.%d.%d", &out[0], &out[1], &out[2]);
  };
  int latest[3], current[3];
  parse(version, latest);
  parse(BOOKSHELF_VERSION, current);
  for (int i = 0; i < 3; ++i)
    if (latest[i] != current[i]) return latest[i] > current[i];
  return false;
}
