#include "SDL_MAINLOOP.h"
#include "utils/sound.h"
#include "utils/controls.h"
#include "utils/camera.h"
#include "utils/argument.h"
#include "utils/menu.h"
#include "utils/state.h"
#include "utils/rewind.h"
#include "utils/overlay.h"
#include "android.h"

#include "core.h"

void obentou_exit(bool background){
    SDL_Log("obentou exit");
    if (background) {
        SDL_Log("Saving emu");
        core_save_emu(&emu_ctx);
    } else {
        sound_close();
        camera_close();
        controls_free();
        core_ctx_close(&emu_ctx);
        controls_save_maps();
        rewind_clear();
        overlay_clear();
    }
}

void setup(){
    setTitle("Obentou");
    onExit = obentou_exit;
    controls_load_maps();

    const char* rom_path;
    const char* bios_path;
    const char* force_core;
    const char* midi_path;
    const char* midi_out;
    int autorun = false;
    argument_get(&rom_path, &bios_path, &force_core, &autorun, &midi_path, &midi_out);

    if(midi_path)
        core_ctx_init_midi(&emu_ctx, midi_path, bios_path, force_core, midi_out);
    else
        core_ctx_init(&emu_ctx, rom_path, bios_path, force_core);

    core_restart(&emu_ctx);

    if(autorun){
        fclose(stdout);
        fclose(stderr);
        if(emu_ctx.core){
            sound_pause(true);
            for(int i = 0; i < autorun; i++)
                emu_ctx.core->run_frame(emu_ctx.emu);
            menu_save_screenshot(&emu_ctx);
        }
        obentou_exit(true);
        exit(EXIT_SUCCESS);
    }

    setWindowSize(512, 512);
}

void loop(){
    if(controls_gamepad_search())
        menu_create(&emu_ctx);
    controls_update();
    camera_update();

    if(hotkeys_released(CONTROL_HOTKEY_DEBUG_VIEW)){
        menu_debug_view(&emu_ctx);
    }

    if(hotkeys_released(CONTROL_HOTKEY_SAVESTATE)){
        state_save_slot(&emu_ctx);
    }

    if(hotkeys_released(CONTROL_HOTKEY_LOADSTATE)){
        state_load_slot(&emu_ctx);
    }

    #if !defined(_EMSCRIPTEN__) && !defined(__ANDROID__)
    if(controls_double_click()){
        menu_fullscreen();
    }
    #endif

    if(hotkeys_released(CONTROL_HOTKEY_OPEN))
        menu_open_rom(&emu_ctx);

    if(hotkeys_released(CONTROL_HOTKEY_OPEN_BIOS))
        menu_open_bios(&emu_ctx);

    if(hotkeys_released(CONTROL_HOTKEY_SPEEDUP) && emu_ctx.speed_level < 3){
        ctx_args_t speed_args = {.ctx = &emu_ctx, .value = emu_ctx.speed_level + 1};
        core_ctx_set_speed(&speed_args);
    }

    if(hotkeys_released(CONTROL_HOTKEY_SLOWDOWN) && emu_ctx.speed_level != 0){
        ctx_args_t speed_args = {.ctx = &emu_ctx, .value = emu_ctx.speed_level - 1};
        core_ctx_set_speed(&speed_args);
    }

    if(hotkeys_released(CONTROL_HOTKEY_RESET))
        core_restart(&emu_ctx);

    if(hotkeys_released(CONTROL_HOTKEY_PAUSE))
        core_switch_pause(&emu_ctx);

     if(hotkeys_pressed(CONTROL_HOTKEY_REWIND) || android_is_rewind()){
        byte_vec_t* prev = rewind_recover_state();
        if(prev){
            emu_ctx.core->loadstate(emu_ctx.emu, prev); 
            sound_pause(true);
            while(!hasRendered())
                emu_ctx.core->run_frame(emu_ctx.emu);
        }
    } else {
        if (emu_ctx.core && emu_ctx.core->savestate && !core_is_paused(&emu_ctx)) {
            byte_vec_t state = emu_ctx.core->savestate(emu_ctx.emu);
            rewind_add_state(&state);
        }
        core_ctx_run_frame(&emu_ctx);
    }
}