#include "Demo.h"

#include <ZeApp.h>

// GUI entry (WINDOWS subsystem on Windows, main elsewhere). The console
// companion target defined by ZEKIT_CONSOLE=ON uses ZEKIT_CONSOLE_APP and the
// same GalleryApp implementation; on Linux the two entries are identical.
#if defined(ZEKIT_GALLERY_CONSOLE)
ZEKIT_CONSOLE_APP(GalleryApp)
#else
ZEKIT_GUI_APP(GalleryApp)
#endif
