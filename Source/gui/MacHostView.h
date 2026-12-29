// Unity Vocal Pro - Peace Audio Labs
// Solo Mac: cuanto del plugin muestra de verdad la ventana del DAW.
#pragma once

namespace uvp
{
    /** Tamano (en puntos) de la parte visible de la vista nativa del plugin y su tamano completo.
        Visible = lo que no queda tapado/recortado por las vistas y la ventana del DAW.
        Devuelve false si la vista no esta en una ventana o no se ve nada. */
    bool getVisibleSizeOfNativeView (void* nativeView, int& visibleW, int& visibleH, int& fullW, int& fullH);
}
