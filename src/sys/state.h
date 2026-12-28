#pragma once
// What the screens read. The services that keep these current (clock, WiFi, weather, power, settings store) arrive
// with the hardware; until then the simulator fills them with fixed values.
#include <stdint.h>
#include <string>
#include <vector>
#include <map>

struct Settings {
  bool h24 = true, dark = false, autoRotate = true, touchWake = false, buzzer = true;
  int sound = 2;            // how loud, while buzzer is on: 1 low, 2 medium, 3 high
  int rot = 0;              // quarter turns clockwise; followed by the IMU while autoRotate
  int sleepMin = 5;         // minutes idle before deep sleep
  int fullEvery = 10;       // partial refreshes between full ones
  int bright = 128;         // frontlight, on boards that have one
  bool fahrenheit = false;
  bool wifiOn = true, bluetooth = true, airplane = false;   // radios, switched from the control centre
  bool tiltTurn = false;    // tilt to turn pages, on boards with an IMU
  int bookFont = 1, bookSpacing = 2;   // reader text size 0..3 (22, 24, 28, 32 px) and line height 0..4 (shown 1..5)
  int bookWeight = 0, bookGap = 0;     // reader text weight 0..2 (shown 1..3) and the gap between paragraphs 0..3
  int bookFace = 0;                    // reader typeface, an index into book::FACES
  int mlFace = 3;                      // a Malayalam book's typeface, an index into fontpack::ML (Noto Serif Malayalam)
  int librarySort = 0;                 // the library's order, a book::Sort
  int mangaCheck = 0;                  // new manga chapters looked for while asleep: 0 every 6 hours, 1 nightly, 2 never
  int readingSort = 0;                 // the reading list's order: 0 newest added, 1 oldest, 2 unread first, 3 title
  int articlesSort = 0;                // the publications' order on the Articles hub: 0 recent post, 1 most unread, 2 title
  int articlesNewest = 0;              // how many of a favourite's newest posts come by themselves: 0 three, 1 five, 2 ten, 3 none
  int articlesCheck = 2;               // new posts looked for while asleep: 0 every 6 hours, 1 nightly, 2 never
  char city[24] = "";
  bool autoLocation = false;   // place from the IP address rather than a chosen city
};
struct Day { int wday = 0, code = 0, lo = 0, hi = 0; };
struct Weather {
  bool valid = false; int code = 0, temp = 0, hi = 0, lo = 0; char cond[24] = "";   // temperatures in Celsius
  int humidity = 0, wind = 0;   // percent, km/h
  Day days[5];                  // today first
};
// what Spotify is playing, as last polled
#define PERCH_VERSION "1.0"     // what a board reports as its firmware: 1.0, 1.1, 1.2 for releases with something new, 1.0.1 for one of small fixes; raised every time (tools/release.py sees to it)
struct Playing { bool valid = false, playing = false; std::string title, artist, device; int posSec = 0, durSec = 0, volume = 0; bool linked = true; };   // linked: the board has a Spotify sign-in
struct Status {
  int hour = 0, min = 0, wday = 0, day = 1, month = 1, year = 2026;   // wday 0 = Sunday, month 1..12
  bool wifi = false; char ssid[33] = "";
  int batPct = 0; bool external = false, charging = false;   // on USB power; the charger is filling the cell
  int batMv = 0, trendMv = 0, bootPct = 0, upMin = 0;   // cell voltage, change over the last 5 minutes, level at boot, minutes since boot
  char ip[16] = ""; int rssi = 0; char host[24] = "perch.local";   // host: the name the board answers to on the network
  bool envValid = false; float inTemp = 0, inHum = 0;
};

// what the last Wi-Fi scan found
struct Network { std::string ssid; int rssi = 0; bool secured = true, saved = false; };
std::vector<Network> networks;
std::vector<std::string> places;   // cities chosen before, most recent first
// A city picked from a search carries the coordinates it was found at, so its forecast is for that city and not for
// whichever one of the same name a second lookup would put first.
struct LatLon { float lat, lon; };
std::map<std::string, LatLon> placeAt;
bool wxStale = false;   // the chosen place moved under the same name: the forecast in hand is for the old one
// the search behind Settings > Location > Other city; the board's network service answers it
struct City { std::string name, region; float lat = 0, lon = 0; };
struct CitySearch { std::string query; int state = 0; std::vector<City> found; } cities;   // state 1: asked, 2: answered, 3: the service could not be reached
// Places that carry their own coordinates, so they never depend on a geocoder ("Kochi" alone is Kochi, Japan there).
// A new device offers them in Settings > Location; the weather service looks a chosen city up here first.
struct KnownPlace { const char *name; float lat, lon; };
static const KnownPlace KNOWN_PLACES[] = {{"Kalamassery", 10.0614f, 76.3263f}, {"Kochi", 9.9399f, 76.2602f}, {"Kanjiramkulam", 8.3598f, 77.0525f}, {"Kumarapuram", 8.5241f, 76.9366f}};

// the book the Home card offers to continue
struct LastBook { bool valid = false; std::string title, path; int chapter = 0, pct = 0; int kind = 0; std::string detail; };   // kind 1: a manga chapter, path "manga:<series>/<chapter>", detail "Ch 112 · p 5/19"; kind 2: a post from Articles, path its file, detail its publication

void (*radiosChanged)();   // set by the board's network service: act on cfg.wifiOn, cfg.bluetooth, cfg.airplane
void (*sleepNow)();        // set by the power manager

Settings cfg; Weather wx; Status st; LastBook last; Playing now;
