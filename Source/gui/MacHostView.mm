// Unity Vocal Pro - Peace Audio Labs
// Solo Mac: lee de AppKit el tamano de la vista del plugin y del contenedor que le da el DAW.
#import <AppKit/AppKit.h>
#include <cmath>
#include "MacHostView.h"

namespace uvp
{
    bool getHostViewSizes (void* nativeView, int& ownW, int& ownH, int& hostW, int& hostH)
    {
        if (nativeView == nullptr)
            return false;

        NSView* view = (__bridge NSView*) nativeView;

        if ([view window] == nil || [view isHiddenOrHasHiddenAncestor])
            return false;

        NSView* host = [view superview];
        if (host == nil)
            return false;

        const NSRect own = [view frame];

        // del contenedor del DAW, solo la parte que de verdad se ve en su ventana:
        // Studio Pro a veces da un contenedor mas grande que la ventana y la ventana lo recorta
        NSRect parent = [host visibleRect];
        if (NSIsEmptyRect (parent))
            parent = [host bounds];

        ownW  = (int) std::lround (own.size.width);
        ownH  = (int) std::lround (own.size.height);
        hostW = (int) std::lround (parent.size.width);
        hostH = (int) std::lround (parent.size.height);
        return true;
    }
}
