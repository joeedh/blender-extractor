/* The wasm module's entry: JavaScript calls BX_GetManager() to reach the bindings
 * (ts/src/index.ts). */

#include "bind/api.h"

extern "C" litestl::binding::BindingManager *BX_GetManager()
{
  return blendex::manager();
}
