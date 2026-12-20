#pragma once
// Internet radio directory: browse and search every station listed on radio-browser.info
// (about 50,000 stations, free and open, no account needed).
#include <Arduino.h>
#include <vector>
#include "storage.h"

enum class DirQuery : uint8_t {
  Top,          // most played worldwide
  Search,       // arg = station name
  ByTag,        // arg = genre tag
  ByCountry,    // arg = 2-letter country code
  TagList,      // list of genres
  CountryList,  // list of countries
};

struct DirCategory {
  String name;    // tag or country name
  String code;    // country code (countries) or tag
  uint16_t count; // stations
};

struct DirStation {
  Station st;       // name + stream URL
  String info;      // "US  128k MP3  jazz"
};

void dirFetch(DirQuery q, const String &arg = "");   // runs in the background
bool dirBusy();
String dirError();
std::vector<DirStation> dirStations();
std::vector<DirCategory> dirCategories();
