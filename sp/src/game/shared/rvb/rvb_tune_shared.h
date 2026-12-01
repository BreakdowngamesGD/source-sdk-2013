//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Live vehicle tuning definitions, wheel catalog, and headlight patterns.
//          Ported from lua/rvb/sh_tune.lua.
//
//=============================================================================//
#ifndef RVB_TUNE_SHARED_H
#define RVB_TUNE_SHARED_H
#ifdef _WIN32
#pragma once
#endif

#include "rvb_shareddefs.h"

enum RVBTuneField_t
{
	RVB_TUNE_HEIGHT_F = 0,
	RVB_TUNE_HEIGHT_R,
	RVB_TUNE_SPRING,
	RVB_TUNE_DAMP,
	RVB_TUNE_WHEEL_F,
	RVB_TUNE_WHEEL_R,
	RVB_TUNE_WIDTH,
	RVB_TUNE_TRACK,
	RVB_TUNE_CAMBER,
	RVB_TUNE_POWER,
	RVB_TUNE_BRAKE,
	RVB_TUNE_STEER,
	RVB_TUNE_FLIP,
	RVB_TUNE_HLSTYLE,
	RVB_TUNE_FIELD_COUNT,
};

struct RVBTuneDef_t
{
	RVBTuneField_t field;
	const char *key;
	const char *label;
	const char *category;
	float minVal;
	float maxVal;
	float defVal;
	int decimals;
	bool isBool;
	bool isChoices;
};

struct RVBHeadlightStyle_t
{
	const char *name;
	const char *tex;
};

struct RVBTuneState_t
{
	float values[RVB_TUNE_FIELD_COUNT];
	float power;
	float brake;
	float steer;
	float spring;
	float damp;
	int headlightStyle;
	int wheelModelIndex;
	float wheelOffset;
	float wheelScale;
	bool flipModel;
	char wheelModelF[MAX_PATH];
	char wheelModelR[MAX_PATH];
	int serial;

	void Reset();
	void Clamp();
	float Get( RVBTuneField_t f ) const { return values[f]; }
	void Set( RVBTuneField_t f, float v );
	void SetByKey( const char *key, float v );
};

const RVBTuneDef_t *RVB_GetTuneDefs( int &outCount );
const RVBTuneDef_t *RVB_FindTuneDef( const char *key );
const RVBHeadlightStyle_t *RVB_GetHeadlightStyles( int &outCount );
const char *RVB_ResolveHeadlightTexture( const RVBVehicleSpec_t &spec, int hlstyle );
void RVB_GetWheelCatalog( CUtlVector<const char *> &outModels );
bool RVB_IsWheelModelFlipped( const char *modelPath );

#endif // RVB_TUNE_SHARED_H
