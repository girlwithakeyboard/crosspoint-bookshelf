#include "UpdateNotice.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include "BookshelfVersion.h"
#ifndef SIMULATOR
#include <Memory.h>
#include "OtaUpdater.h"
#endif

namespace updateNotice {
namespace {
constexpr const char* PATH = "/.crosspoint/update_available.txt";
bool checkedThisBoot = false;
bool cacheLoaded = false;
std::string cached;

std::string trimmed(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
  if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
  return s;
}
}  // namespace

std::string available() {
  if (!cacheLoaded) {
    cacheLoaded = true;
    std::string text;
    if (Storage.exists(PATH) && Storage.readFileToString("UPD", PATH, 64, text)) cached = trimmed(text);
  }
  // Installed since (by SD card or over Wi-Fi): nothing to show.
  return bookshelfIsNewer(cached.c_str()) ? cached : std::string();
}

bool checkAfterWifiConnect() {
  if (checkedThisBoot) return false;
  checkedThisBoot = true;
#ifdef SIMULATOR
  return false;  // no OTA code in the simulator
#else
  auto updater = makeUniqueNoThrow<OtaUpdater>();
  if (!updater) return false;
  if (updater->checkForUpdate() != OtaUpdater::OK || !updater->isUpdateNewer()) {
    LOG_INF("UPD", "No newer Bookshelf release");
    return false;
  }
  cached = trimmed(updater->getLatestVersion());
  cacheLoaded = true;
  Storage.ensureDirectoryExists("/.crosspoint");
  Storage.writeFile(PATH, String(cached.c_str()));
  LOG_INF("UPD", "Bookshelf %s is available", cached.c_str());
  return true;
#endif
}
}  // namespace updateNotice
