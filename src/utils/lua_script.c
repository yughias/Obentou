#include "utils/lua_script.h"

#include "SDL3/SDL.h"
#include "lauxlib.h"
#include "lualib.h"

#include "core.h"

/*
 * Runs a Lua script: its top level once at load, then on_frame / on_script1 / on_script2.
 * The emulator state is exposed by SWIG (src/lua/emu.i): one module per core, opened for the
 * running core. Before every call the global `emu` is set again, because the state is
 * reallocated on reset or when another ROM is opened.
 */

#define MAX_MODULES 32

typedef struct { const char* name; lua_CFunction open; } module_t;
static module_t modules[MAX_MODULES];
static int n_modules;
static lua_State* L;
static const core_t* opened_core;

void lua_script_register(const char* core_name, lua_CFunction open){
    if(n_modules < MAX_MODULES)
        modules[n_modules++] = (module_t){ core_name, open };
}

/* stdout is not visible on Android and the web: log through SDL and show errors in a dialog */
static void report(const char* what, const char* msg){
    SDL_Log("Lua %s: %s", what, msg);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Lua", msg, NULL);
}

static int print(lua_State* l){
    luaL_Buffer b;
    luaL_buffinit(l, &b);
    for(int i = 1; i <= lua_gettop(l); i++){
        lua_getglobal(l, "tostring");
        lua_pushvalue(l, i);
        lua_call(l, 1, 1);
        if(i > 1) luaL_addchar(&b, '\t');
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    SDL_Log("%s", lua_tostring(l, -1));
    return 0;
}

/* emu = <module of the running core>.emu(), opening that module the first time */
static int bind_emu(lua_State* l){
    if(opened_core != emu_ctx.core){
        lua_pushnil(l);
        for(int i = 0; emu_ctx.core && i < n_modules; i++)
            if(!SDL_strcasecmp(modules[i].name, emu_ctx.core->name)){
                lua_pop(l, 1);
                lua_pushcfunction(l, modules[i].open);
                lua_call(l, 0, 1);
            }
        lua_setfield(l, LUA_REGISTRYINDEX, "emu.module");
        opened_core = emu_ctx.core;
    }
    lua_getfield(l, LUA_REGISTRYINDEX, "emu.module");
    if(lua_isnil(l, -1) || !emu_ctx.emu)
        lua_pushnil(l);
    else {
        lua_getfield(l, -1, "emu");
        lua_call(l, 0, 1);
    }
    lua_setglobal(l, "emu");
    return 0;
}

void lua_script_close(void){
    if(L) lua_close(L);
    L = NULL;
    opened_core = NULL;
}

void lua_script_load(const char* path){
    lua_script_close();
    if(!path) return;

    size_t size;
    void* data = SDL_LoadFile(path, &size);
    if(!data){
        report("cannot read", path);
        return;
    }

    L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "print", print);
    if(lua_cpcall(L, bind_emu, NULL) || luaL_loadbuffer(L, data, size, path) || lua_pcall(L, 0, 0, 0)){
        report("error", lua_tostring(L, -1));
        lua_script_close();
    }
    SDL_free(data);
}

void lua_script_call(const char* function){
    if(!L) return;
    lua_getglobal(L, function);
    if(!lua_isfunction(L, -1)){
        lua_pop(L, 1);
        return;
    }
    if(lua_cpcall(L, bind_emu, NULL) || lua_pcall(L, 0, 0, 0)){
        report(function, lua_tostring(L, -1));
        lua_script_close();
    }
}
