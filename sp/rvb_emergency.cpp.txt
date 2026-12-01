//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Emergency light strobe evaluation and color mapping.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_emergency.h"
#include <math.h>

#include "tier0/memdbgon.h"

bool RVB_EvalEmergencyLight( RVBEmergencyPattern_t pattern, float rate, int group, float timeSec )
{
	float r = ( rate > 0.1f ) ? rate : 2.5f;
	float phase = fmodf( timeSec * r, 1.0f );
	if ( phase < 0.0f )
		phase += 1.0f;

	switch ( pattern )
	{
	case RVB_EMERG_SINGLE:
	{
		bool firstHalf = ( phase < 0.45f );
		return ( group == 1 ) ? firstHalf : !firstHalf && ( phase >= 0.50f && phase < 0.95f );
	}
	case RVB_EMERG_DOUBLE:
	{
		if ( group == 1 )
			return ( phase < 0.16f ) || ( phase >= 0.24f && phase < 0.40f );
		else
			return ( phase >= 0.50f && phase < 0.66f ) || ( phase >= 0.74f && phase < 0.90f );
	}
	case RVB_EMERG_ALTERNATING:
	default:
	{
		int step = (int)( phase * 4.0f );
		if ( group == 1 )
			return ( step == 0 || step == 2 );
		return ( step == 1 || step == 3 );
	}
	}
}

Color RVB_GetEmergencyColor( const char *name )
{
	if ( !name )
		return Color( 255, 40, 40, 255 );
	if ( !Q_stricmp( name, "blue" ) )
		return Color( 40, 110, 255, 255 );
	if ( !Q_stricmp( name, "white" ) )
		return Color( 245, 250, 255, 255 );
	if ( !Q_stricmp( name, "amber" ) )
		return Color( 255, 175, 25, 255 );
	return Color( 255, 35, 35, 255 );
}
