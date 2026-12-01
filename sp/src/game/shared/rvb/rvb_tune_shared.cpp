//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Live vehicle tuning definitions, wheel catalog, and headlight patterns.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_tune_shared.h"
#include "filesystem.h"

#include "tier0/memdbgon.h"

static const RVBTuneDef_t s_TuneDefs[RVB_TUNE_FIELD_COUNT] =
{
	{ RVB_TUNE_HEIGHT_F, "heightF", "Front ride height (in)",  "Suspension", -6.0f,  10.0f, 0.0f, 1, false, false },
	{ RVB_TUNE_HEIGHT_R, "heightR", "Rear ride height (in)",   "Suspension", -6.0f,  10.0f, 0.0f, 1, false, false },
	{ RVB_TUNE_SPRING,   "spring",  "Spring stiffness",        "Suspension",  0.4f,   2.5f, 1.0f, 2, false, false },
	{ RVB_TUNE_DAMP,     "damp",    "Damping",                 "Suspension",  0.4f,   2.5f, 1.0f, 2, false, false },
	{ RVB_TUNE_WHEEL_F,  "wheelF",  "Front wheel size",        "Wheels",      0.6f,   1.6f, 1.0f, 2, false, false },
	{ RVB_TUNE_WHEEL_R,  "wheelR",  "Rear wheel size",         "Wheels",      0.6f,   1.6f, 1.0f, 2, false, false },
	{ RVB_TUNE_WIDTH,    "width",   "Wheel width",             "Wheels",      0.5f,   2.0f, 1.0f, 2, false, false },
	{ RVB_TUNE_TRACK,    "track",   "Wheel spacing (in)",      "Wheels",     -4.0f,   8.0f, 0.0f, 1, false, false },
	{ RVB_TUNE_CAMBER,   "camber",  "Camber (deg, - = top in)", "Wheels",    -12.0f,  12.0f, 0.0f, 1, false, false },
	{ RVB_TUNE_POWER,    "power",   "Engine power",            "Drivetrain",  0.25f,  3.0f, 1.0f, 2, false, false },
	{ RVB_TUNE_BRAKE,    "brake",   "Brake strength",          "Drivetrain",  0.25f,  2.5f, 1.0f, 2, false, false },
	{ RVB_TUNE_STEER,    "steer",   "Steering lock",           "Drivetrain",  0.5f,   1.5f, 1.0f, 2, false, false },
	{ RVB_TUNE_FLIP,     "flip",    "Flip wheel faces",        "Wheels",      0.0f,   1.0f, 0.0f, 0, true,  false },
	{ RVB_TUNE_HLSTYLE,  "hlstyle", "Headlight beam",          "Lights",      0.0f,  10.0f, 0.0f, 0, false, true  },
};

static const RVBHeadlightStyle_t s_HeadlightStyles[] =
{
	{ "Halogen",  "effects/rvb_headlights/hl_halogen" },
	{ "LED",      "effects/rvb_headlights/hl_led" },
	{ "LED 2",    "effects/rvb_headlights/hl_led2" },
	{ "Modern",   "effects/rvb_headlights/hl_modern" },
	{ "Modern 2", "effects/rvb_headlights/hl_modern2" },
	{ "Modern 3", "effects/rvb_headlights/hl_modern3" },
	{ "Old",      "effects/rvb_headlights/hl_old" },
	{ "Round",    "effects/rvb_headlights/hl_round" },
	{ "Utility",  "effects/rvb_headlights/hl_utility" },
	{ "Police",   "effects/rvb_headlights/policelight" },
};

static const char * const s_DefaultWheels[] =
{
	"models/props_vehicles/tire001c_car.mdl",
	"models/props_vehicles/tire001b_truck.mdl",
	"models/props_vehicles/tire001a_tractor.mdl",
	"models/props_vehicles/apc_tire001.mdl",
	"models/props_vehicles/carparts_wheel01a.mdl",
	"models/rvb/wheels/sema_grappler.mdl",
};

void RVBTuneState_t::Reset()
{
	for ( int i = 0; i < RVB_TUNE_FIELD_COUNT; ++i )
		values[i] = s_TuneDefs[i].defVal;
	power = 1.0f;
	brake = 1.0f;
	steer = 1.0f;
	spring = 1.0f;
	damp = 1.0f;
	headlightStyle = 0;
	wheelModelIndex = 0;
	wheelOffset = 0.0f;
	wheelScale = 1.0f;
	flipModel = false;
	wheelModelF[0] = '\0';
	wheelModelR[0] = '\0';
	serial++;
}

void RVBTuneState_t::Clamp()
{
	power = clamp( power, 0.25f, 3.0f );
	brake = clamp( brake, 0.25f, 2.5f );
	steer = clamp( steer, 0.5f, 1.5f );
	spring = clamp( spring, 0.4f, 2.5f );
	damp = clamp( damp, 0.4f, 2.5f );
	headlightStyle = clamp( headlightStyle, 0, ARRAYSIZE( s_HeadlightStyles ) );
	wheelModelIndex = clamp( wheelModelIndex, 0, ARRAYSIZE( s_DefaultWheels ) );
	wheelOffset = clamp( wheelOffset, -8.0f, 12.0f );
	wheelScale = clamp( wheelScale, 0.5f, 2.0f );

	values[RVB_TUNE_POWER] = power;
	values[RVB_TUNE_BRAKE] = brake;
	values[RVB_TUNE_STEER] = steer;
	values[RVB_TUNE_SPRING] = spring;
	values[RVB_TUNE_DAMP] = damp;
	values[RVB_TUNE_HLSTYLE] = (float)headlightStyle;
	values[RVB_TUNE_TRACK] = wheelOffset;
	values[RVB_TUNE_WHEEL_F] = wheelScale;
	values[RVB_TUNE_WHEEL_R] = wheelScale;
	values[RVB_TUNE_FLIP] = flipModel ? 1.0f : 0.0f;
}

void RVBTuneState_t::Set( RVBTuneField_t f, float v )
{
	if ( f < 0 || f >= RVB_TUNE_FIELD_COUNT )
		return;
	const RVBTuneDef_t &d = s_TuneDefs[f];
	v = clamp( v, d.minVal, d.maxVal );
	if ( d.isBool )
		v = ( v > 0.5f ) ? 1.0f : 0.0f;
	values[f] = v;

	switch ( f )
	{
	case RVB_TUNE_POWER:   power = v; break;
	case RVB_TUNE_BRAKE:   brake = v; break;
	case RVB_TUNE_STEER:   steer = v; break;
	case RVB_TUNE_SPRING:  spring = v; break;
	case RVB_TUNE_DAMP:    damp = v; break;
	case RVB_TUNE_HLSTYLE: headlightStyle = (int)( v + 0.5f ); break;
	case RVB_TUNE_TRACK:   wheelOffset = v; break;
	case RVB_TUNE_WHEEL_F:
	case RVB_TUNE_WHEEL_R: wheelScale = v; break;
	case RVB_TUNE_FLIP:    flipModel = ( v > 0.5f ); break;
	default: break;
	}
	serial++;
}

void RVBTuneState_t::SetByKey( const char *key, float v )
{
	const RVBTuneDef_t *d = RVB_FindTuneDef( key );
	if ( d )
		Set( d->field, v );
}

const RVBTuneDef_t *RVB_GetTuneDefs( int &outCount )
{
	outCount = RVB_TUNE_FIELD_COUNT;
	return s_TuneDefs;
}

const RVBTuneDef_t *RVB_FindTuneDef( const char *key )
{
	if ( !key )
		return NULL;
	for ( int i = 0; i < RVB_TUNE_FIELD_COUNT; ++i )
	{
		if ( !Q_stricmp( s_TuneDefs[i].key, key ) )
			return &s_TuneDefs[i];
	}
	return NULL;
}

const RVBHeadlightStyle_t *RVB_GetHeadlightStyles( int &outCount )
{
	outCount = ARRAYSIZE( s_HeadlightStyles );
	return s_HeadlightStyles;
}

const char *RVB_ResolveHeadlightTexture( const RVBVehicleSpec_t &spec, int hlstyle )
{
	if ( hlstyle >= 1 && hlstyle <= ARRAYSIZE( s_HeadlightStyles ) )
		return s_HeadlightStyles[hlstyle - 1].tex;
	if ( spec.headlightTexture && spec.headlightTexture[0] )
		return spec.headlightTexture;
	return s_HeadlightStyles[0].tex;
}

void RVB_GetWheelCatalog( CUtlVector<const char *> &outModels )
{
	outModels.RemoveAll();
	for ( int i = 0; i < ARRAYSIZE( s_DefaultWheels ); ++i )
	{
		outModels.AddToTail( s_DefaultWheels[i] );
	}
}

bool RVB_IsWheelModelFlipped( const char *modelPath )
{
	if ( !modelPath )
		return false;
	return Q_stricmp( modelPath, "models/rvb/wheels/sema_grappler.mdl" ) == 0;
}
