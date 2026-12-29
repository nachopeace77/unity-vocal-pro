// Unity Vocal Pro - Peace Audio Labs
// Solo Mac: lee de AppKit cuanto del plugin se ve de verdad dentro de la ventana del DAW.
#import <AppKit/AppKit.h>
#include <cmath>
#include "MacHostView.h"

namespace uvp
{
    bool getVisibleSizeOfNativeView (void* nativeView, int& visibleW, int& visibleH, int& fullW, int& fullH)
    {
        if (nativeView == nullptr)
            return false;

        NSView* view = (__bridge NSView*) nativeView;

        if ([view window] == nil || [view isHiddenOrHasHiddenAncestor])
            return false;

        // visibleRect: la parte de la vista que no recortan sus contenedores (la ventana del DAW incluida)
        const NSRect visible = [view visibleRect];
        const NSRect full    = [view bounds];

        if (NSIsEmptyRect (visible))
            return false;

        visibleW = (int) std::floor (visible.size.width);
        visibleH = (int) std::floor (visible.size.height);
        fullW    = (int) std::floor (full.size.width);
        fullH    = (int) std::floor (full.size.height);
        return true;
    }
}
