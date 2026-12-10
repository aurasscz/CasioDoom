//-----------------------------------------------------------------------------
//
// Copyright (C) 1993-1996 by id Software, Inc.
// CasioDoom changes: GPL, see LICENSE.
//
// DESCRIPTION:
//	System specific interface stuff.
//
//-----------------------------------------------------------------------------

#ifndef __R_DRAW__
#define __R_DRAW__

extern const lighttable_t*	dc_colormap;
extern int		dc_x;
extern int		dc_yl;
extern int		dc_yh;
extern fixed_t		dc_iscale;
extern fixed_t		dc_texturemid;

// first pixel in a column
extern const byte*	dc_source;		

// The span blitting interface.
// Hook in assembler or system specific BLT
//  here.
void 	R_DrawColumn (void);

// The Spectre/Invisibility effect.
void 	R_DrawFuzzColumn (void);

extern int		ds_y;
extern int		ds_x1;
extern int		ds_x2;

extern const lighttable_t*	ds_colormap;

extern fixed_t		ds_xfrac;
extern fixed_t		ds_yfrac;
extern fixed_t		ds_xstep;
extern fixed_t		ds_ystep;

// start of a flat tile image
extern const byte*	ds_source;
// the sectors of a flat that a gap in DOOM.CWD splits (W_FlatSectors)
extern const byte*	ds_sectors[8];		

// Span blitting for rows, floor/ceiling.
// No Sepctre effect needed.
void 	R_DrawSpan (void);
// The same for a flat split by a gap in DOOM.CWD: from ds_sectors.
void 	R_DrawSpanSplit (void);

#endif
