/*
 * SPDX-FileCopyrightText: 2012 Cowomaly <cowomaly@nullium.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include "engine/SDL_include.h"

struct SDLContext {
  SDL_Window_unique_ptr window;
  SDL_Renderer_unique_ptr renderer;
  SDL_Texture_unique_ptr texture;

  ~SDLContext() {
    texture.reset();
    renderer.reset();
    window.reset();
  }
};
