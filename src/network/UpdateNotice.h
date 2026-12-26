#pragma once

#include <string>

// "A new CrossPoint Bookshelf is out": checked quietly once per boot when the
// reader joins Wi-Fi, remembered on the card, and shown on the home screen
// until it is installed.
namespace updateNotice {
// Call right after Wi-Fi connects. Checks GitHub at most once per boot; returns
// true when it found a newer release this time.
bool checkAfterWifiConnect();
// The newer release's version ("1.4"), or empty when this build is current.
std::string available();
}  // namespace updateNotice
