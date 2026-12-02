#ifndef __LUA_SCRIPT_H__
#define __LUA_SCRIPT_H__

#include "lua.h"

void lua_script_load(const char* path);
void lua_script_call(const char* function);
void lua_script_close(void);

/* called by the SWIG modules generated from src/lua/emu.i, one per core */
void lua_script_register(const char* core_name, lua_CFunction open);

#endif
