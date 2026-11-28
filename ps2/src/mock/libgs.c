/*
 *  PS2 port: LIBGS globals. Real, not mocks: the game only reads these matrices.
 *  GsIDMATRIX itself is defined by the game (MAIN.C).
 *  GsWSMATRIX / GsMWSMATRIX are written by LIBGS's view functions on the PS1, which the game
 *  does not call; they start as identity.
 */
#include <LIBGS.H>

#define IDENTITY { { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } }, { 0, 0, 0 } }

MATRIX GsIDMATRIX2 = IDENTITY;
MATRIX GsWSMATRIX = IDENTITY;
MATRIX GsMWSMATRIX = IDENTITY;
MATRIX GsLIGHTWSMATRIX = IDENTITY;
