// Emacs style mode select   -*- C++ -*- 
//-----------------------------------------------------------------------------
//
// $Id:$
//
// Copyright (C) 1993-1996 by id Software, Inc.
//
// This source is available for distribution and/or modification
// only under the terms of the DOOM Source Code License as
// published by id Software. All rights reserved.
//
// The source is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// FITNESS FOR A PARTICULAR PURPOSE. See the DOOM Source Code License
// for more details.
//
// DESCRIPTION:
//	Refresh/render internal state variables (global).
//
//-----------------------------------------------------------------------------


#ifndef __R_STATE__
#define __R_STATE__

// Need data structure definitions.
#include "d_player.h"
#include "r_data.h"
#include "w_wad.h"






//
// Refresh internal data structures,
//  for rendering.
//

// needed for texture pegging
// (these tables are read in place in DOOM.CWD, like the level data)
extern const byte* const*	texinfosecs;
extern const byte* const*	flatinfosecs;
#define TEXINFO(i)	W_REC(texinfosecs, texinfo_t, i)
#define FLATINFO(i)	W_REC(flatinfosecs, flatinfo_t, i)
extern int		numtextures;
extern int		numflats;
extern int		gfxshift;
#define textureheight(t)	((fixed_t)TEXINFO(t)->height << FRACBITS)

// needed for pre rendering (fracs)





// the light tables (COLORMAPSIZE bytes each), see COLORMAP() in r_main.h
extern const byte* const*	colormapsecs;

extern int		viewwidth;
extern int		scaledviewwidth;
extern int		viewheight;

extern int		firstflat;

// for global animation
extern short*		flattranslation;	
extern short*		texturetranslation;	


// Sprite....
extern int		firstspritelump;
extern int		lastspritelump;
extern int		numspritelumps;



//
// Lookup tables for map data.
//
extern int		numsprites;
extern const byte* const*	spritesecs;
extern const byte* const*	spriteframesecs;
#define SPRITEDEF(i)	W_REC(spritesecs, spritedef_t, i)
#define SPRITEFRAME(i)	W_REC(spriteframesecs, spriteframe_t, i)

// The static level data stays in DOOM.CWD; these are the addresses of
// the sectors of its lumps (see W_LumpSectors).  Use the accessors below.
extern int		numvertexes;
extern const byte* const*	vertexsecs;

extern int		numsegs;
extern const byte* const*	segsecs;

extern int		numsectors;
extern sector_t*	sectors;
extern const byte* const*	mapsecsecs;
extern const byte* const*	seclinesecs;

extern int		numsubsectors;
extern const byte* const*	subsectorsecs;

extern int		numnodes;
extern const byte* const*	nodesecs;

extern int		numlines;
extern const byte* const*	linesecs;
extern linedata_t*	linedata;

extern int		numsides;
extern const byte* const*	sidesecs;
extern byte*		sideswitched;


//
// POV data.
//
extern fixed_t		viewx;
extern fixed_t		viewy;
extern fixed_t		viewz;

extern angle_t		viewangle;
extern player_t*	viewplayer;


// ?
extern angle_t		clipangle;

extern const unsigned char viewangletox[FINEANGLES/2];
extern const angle_t	xtoviewangle[SCREENWIDTH+1];
//extern fixed_t		finetangent[FINEANGLES/2];

extern fixed_t		rw_distance;
extern angle_t		rw_normalangle;



// angle to line origin
extern int		rw_angle1;

// Segs count?
extern int		sscount;

extern visplane_t*	floorplane;
extern visplane_t*	ceilingplane;



//
// Accessors for the pointer-free level structures.
//
#define VERTEX(i)	W_REC(vertexsecs, vertex_t, i)
#define SEG(i)		W_REC(segsecs, seg_t, i)
#define MAPSEC(i)	W_REC(mapsecsecs, mapsec_t, i)
#define SECLINE(i)	(*W_REC(seclinesecs, unsigned short, i))
#define SUBSECTOR(i)	W_REC(subsectorsecs, subsector_t, i)
#define NODE(i)		W_REC(nodesecs, node_t, i)
#define LINE(i)		W_REC(linesecs, line_t, i)
#define SIDE(i)		W_REC(sidesecs, side_t, i)

#define LN_V1(l)	VERTEX((l)->v1)
#define LN_V2(l)	VERTEX((l)->v2)
#define LN_FRONT(l)	((l)->frontsector < 0 ? (sector_t *)0 : &sectors[(l)->frontsector])
#define LN_BACK(l)	((l)->backsector < 0 ? (sector_t *)0 : &sectors[(l)->backsector])
#define LN_DATA(l)	(linedata[(l)->index])
#define LN_SPECIAL(l)	(LN_DATA(l).special)
#define SG_V1(s)	VERTEX((s)->v1)
#define SG_V2(s)	VERTEX((s)->v2)
#define SG_FRONT(s)	(&sectors[(s)->frontsector])
#define SG_BACK(s)	((s)->backsector < 0 ? (sector_t *)0 : &sectors[(s)->backsector])
#define SG_SIDE(s)	SIDE((s)->sidedef)
#define SG_LINE(s)	LINE((s)->linedef)
#define SS_SECTOR(ss)	(&sectors[(ss)->sector])
#define SD_SECTOR(sd)	(&sectors[(sd)->sector])
#define SEC_ROM(sec)	MAPSEC((sec) - sectors)
#define SEC_TAG(sec)	(SEC_ROM(sec)->tag)
#define SEC_LINECOUNT(sec) (SEC_ROM(sec)->linecount)
#define SEC_LINE(sec,i)	LINE(SECLINE(SEC_ROM(sec)->firstline + (i)))

#endif
//-----------------------------------------------------------------------------
//
// $Log:$
//
//-----------------------------------------------------------------------------
