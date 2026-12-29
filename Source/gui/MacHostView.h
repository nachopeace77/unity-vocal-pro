// Unity Vocal Pro - Peace Audio Labs
// Solo Mac: tamano real del espacio que el DAW le da al plugin.
#pragma once

namespace uvp
{
    /** Tamano (en puntos) de la vista nativa del plugin y de la parte VISIBLE del contenedor del DAW que la aloja (su vista padre, recortada por la ventana).
        Devuelve false si la vista no esta en una ventana visible o no tiene contenedor. */
    bool getHostViewSizes (void* nativeView, int& ownW, int& ownH, int& hostW, int& hostH);
}
