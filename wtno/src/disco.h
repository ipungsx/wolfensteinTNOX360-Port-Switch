// wtno - the four discs of Wolfenstein: The New Order (Xbox 360) as folders, and the disc swaps between them.
//
// On the Xbox 360, Disc 1 is the install disc (the game copies its shared data, about 6.5 GB, into game data packages
// on the hard drive) and Discs 2 to 4 are the play discs (chapters 1 to 4, 5 to 11, 12 to 16). The four default.xex
// carry the same code (only their encryption and media ID differ), so one recompiled program serves all four.
//
// Next to the NRO:
//   game/disc1/  game/disc2/  game/disc3/  game/disc4/     each disc extracted whole (default.xex, dvdN.discid, base/,
//                                                          virtualtextures/), never merged: the same names hold
//                                                          different data on each disc.
//   wtno_disco.txt     the disc "in the tray" (the last one the game asked for), read at start.
//   wtno_relanzar.bin  written when the game relaunches itself after a swap (its launch data), read once at start.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace wtno::disco {

// The folder of the disc to start from: the one in wtno_disco.txt, else the first of game/disc1..4 that exists,
// else game/ itself (one disc extracted straight into game/). Empty when there is none.
std::filesystem::path CarpetaInicial(const std::filesystem::path& carpeta_programa);

// After the file system is up: each disc folder as its own device, so a swap only moves game:\ and d:\. Also hands
// the launch data of a relaunch back to XAM (XamLoaderGetLaunchData).
void Instalar();

// The disc in use (1 to 4; 0 when the game runs from a single folder).
uint32_t Actual();

// After a relaunch: the line to show over the game for its first seconds ("DISC 2 - CONTINUING"); empty otherwise.
std::string AvisoRelanzamiento();

}  // namespace wtno::disco
