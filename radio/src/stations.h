// The stations on the dial. Requirements: plain http:// address, MP3 stream.
// tools/check_stations.py tests every address in this file.
#pragma once
struct BuiltinStation { const char *name, *genre, *url; };
static const BuiltinStation BUILTIN[] = {
    {"Groove Salad", "Ambient and downtempo", "http://ice1.somafm.com/groovesalad-128-mp3"},
    {"Drone Zone", "Atmospheric space music", "http://ice1.somafm.com/dronezone-128-mp3"},
    {"Secret Agent", "Spy lounge soundtracks", "http://ice1.somafm.com/secretagent-128-mp3"},
    {"Underground 80s", "Synthpop and new wave", "http://ice1.somafm.com/u80s-128-mp3"},
    {"Left Coast 70s", "Mellow 70s rock", "http://ice1.somafm.com/seventies-128-mp3"},
    {"Indie Pop Rocks", "Indie pop", "http://ice1.somafm.com/indiepop-128-mp3"},
    {"Boot Liquor", "Americana and country", "http://ice1.somafm.com/bootliquor-128-mp3"},
    {"Seven Inch Soul", "Vintage soul 45s", "http://ice1.somafm.com/7soul-128-mp3"},
    {"Reggae", "Ska, rocksteady, reggae", "http://ice1.somafm.com/reggae-128-mp3"},
    {"Metal Detector", "Metal of every kind", "http://ice1.somafm.com/metal-128-mp3"},
    {"DEF CON Radio", "Music for hacking", "http://ice1.somafm.com/defcon-128-mp3"},
    {"Sonic Universe", "Modern jazz", "http://ice1.somafm.com/sonicuniverse-128-mp3"},
    {"Radio Paradise", "Eclectic rock mix", "http://stream.radioparadise.com/mp3-128"},
    {"Radio Swiss Pop", "Easy pop hits", "http://stream.srg-ssr.ch/m/rsp/mp3_128"},
    {"WWOZ New Orleans", "Jazz, blues, funk", "http://wwoz-sc.streamguys1.com/wwoz-hi.mp3"},
    {"WFMU", "Freeform, New Jersey", "http://stream0.wfmu.org/freeform-128k"},
    {"FIP Paris", "Jazz, chanson, world", "http://icecast.radiofrance.fr/fip-midfi.mp3"},
    {"Radio Swiss Jazz", "Jazz and swing", "http://stream.srg-ssr.ch/m/rsj/mp3_128"},
    {"Swiss Classic", "Classical", "http://stream.srg-ssr.ch/m/rsc_de/mp3_128"},
    {"NPR", "News and talk", "http://npr-ice.streamguys1.com/live.mp3"},
    {"Beat Blender", "Deep house", "http://ice1.somafm.com/beatblender-128-mp3"},
    {"BBC World Service", "World news", "http://stream.live.vc.bbcmedia.co.uk/bbc_world_service"},
};
static const int BUILTIN_COUNT = sizeof(BUILTIN) / sizeof(BUILTIN[0]);
