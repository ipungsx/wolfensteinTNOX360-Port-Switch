#pragma once

// The port's graphics options menu: ZL + ZR + Minus opens it over the game (wtno_menu.cpp).

#include <cstdint>
#include <string>
#include <vector>

#include <rex/x360/render_hooks.h>

namespace rex {
class Runtime;
namespace memory {
class Memory;
}
}

namespace wtno::menu {

// The saved choices (wtno_opciones.toml next to the NRO), applied over wtno.toml. Called before the cvars are final:
// the GPU clock and the texture filtering only take effect at start.
void CargarOpciones();

// Puts the menu on the controller (the game sees the controller idle while it is open).
void Instalar();

// Syncs menu graphics CVars and disables redundant GPU occlusion passes in guest memory (live, called on swap).
void SincronizarInvitado(rex::memory::Memory* mem, bool en_escena_3d = false);

// Shows a temporary overlay banner for `segundos` without spawning a detached thread (libnx has no pthread_detach).
void MostrarAviso(std::vector<std::string> lineas, uint32_t segundos);
void ActualizarAviso();

// The renderer's image settings from the menu: FXAA, brightness and gamma in the output pass.
rex::x360::RenderHooks& Hooks();

}  // namespace wtno::menu
