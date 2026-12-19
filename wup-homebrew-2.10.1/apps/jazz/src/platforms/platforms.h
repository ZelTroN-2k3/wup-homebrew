
/**
 *
 * @file platforms.h
 *
 * Part of the OpenJazz project
 *
 * @par Licence:
 * Copyright (c) 2015-2026 Carsten Teibes
 *
 * OpenJazz is distributed under the terms of
 * the GNU General Public License, version 2.0
 *
 */


#ifndef _PLATFORMS_H
#define _PLATFORMS_H

#include "OpenJazz.h"
#ifdef __WUP__
#define NO_RESIZE 1
#define FULLSCREEN_ONLY 1
#define SOUND_FREQ 24000
#define SOUND_SAMPLES 240
#define MUSIC_SETTINGS 0
#include "platform_interface.h"
class WupPlatform final : public IPlatform {
public:
	void AddGamePaths() override;
};
#else
#include "3ds.h"
#include "apple.h"
#include "android.h"
#include "dingoo.h"
#include "emscripten.h"
#include "gameshell.h"
#include "gp2x_wiz_canoo.h"
#include "haiku.h"
#include "psp.h"
#include "psvita.h"
#include "riscos.h"
#include "switch.h"
#include "wii.h"
#include "windows.h"
#include "xdg.h"

#include "platform_interface.h"

class DefaultPlatform final : public IPlatform {
};
#endif

EXTERN IPlatform* platform;

#endif
