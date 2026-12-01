//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side temporary entity effects for RVB:
//          rvb_bullet_impact, rvb_cannon_blast, rvb_impact,
//          rvb_shell_impact, rvb_smokegrenade, rvb_tracer.
//
//=============================================================================//
#include "cbase.h"
#include "c_te_effect_dispatch.h"
#include "c_rvb_base.h"
#include "particles_simple.h"
#include "fx.h"
#include "fx_line.h"
#include "dlight.h"
#include "iefx.h"
#include "engine/IEngineSound.h"
#include "c_te_legacytempents.h"
#include "beamdraw.h"
#include "decals.h"
#include "ClientEffectPrecacheSystem.h"

#include "tier0/memdbgon.h"

CLIENTEFFECT_REGISTER_BEGIN( PrecacheRVBEffects )
	CLIENTEFFECT_MATERIAL( "particle/particle_smokegrenade" )
	CLIENTEFFECT_MATERIAL( "effects/fleck_cement1" )
	CLIENTEFFECT_MATERIAL( "effects/fleck_cement2" )
	CLIENTEFFECT_MATERIAL( "effects/spark" )
	CLIENTEFFECT_MATERIAL( "effects/muzzleflash1" )
	CLIENTEFFECT_MATERIAL( "effects/muzzleflash2" )
	CLIENTEFFECT_MATERIAL( "effects/muzzleflash3" )
	CLIENTEFFECT_MATERIAL( "effects/muzzleflash4" )
	CLIENTEFFECT_MATERIAL( "particles/flamelet1" )
	CLIENTEFFECT_MATERIAL( "particles/flamelet2" )
	CLIENTEFFECT_MATERIAL( "particles/flamelet3" )
CLIENTEFFECT_REGISTER_END()

static void MatSurfaceColor( int mat, byte &r, byte &g, byte &b )
{
	switch ( mat )
	{
	case CHAR_TEX_DIRT:		r = 120; g = 100; b = 76; break;
	case CHAR_TEX_FOLIAGE:	r = 110; g = 104; b = 78; break;
	case CHAR_TEX_SAND:		r = 196; g = 176; b = 136; break;
	case CHAR_TEX_SNOW:		r = 235; g = 238; b = 245; break;
	case CHAR_TEX_CONCRETE: r = 150; g = 148; b = 142; break;
	case CHAR_TEX_WOOD:		r = 130; g = 104; b = 74; break;
	default:				r = 140; g = 134; b = 124; break;
	}
}

static SimpleParticle *SpawnSimplePuff( CSimpleEmitter *pEm, const char *matName, const Vector &pos, const Vector &vel,
	float life, byte sa, byte ea, float ssz, float esz, byte r, byte g, byte b )
{
	PMaterialHandle hMat = pEm->GetPMaterial( matName );
	SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hMat, pos );
	if ( p )
	{
		p->m_Pos = pos;
		p->m_vecVelocity = vel;
		p->m_flDieTime = life;
		p->m_flLifetime = 0.0f;
		p->m_uchStartAlpha = sa;
		p->m_uchEndAlpha = ea;
		p->m_uchStartSize = (byte)clamp( ssz, 1.0f, 255.0f );
		p->m_uchEndSize = (byte)clamp( esz, 1.0f, 255.0f );
		p->m_flRoll = RandomFloat( 0.0f, 360.0f );
		p->m_flRollDelta = RandomFloat( -0.8f, 0.8f );
		p->m_uchColor[0] = r;
		p->m_uchColor[1] = g;
		p->m_uchColor[2] = b;
		p->m_iFlags = 0;
	}
	return p;
}

//-----------------------------------------------------------------------------
// rvb_bullet_impact
//-----------------------------------------------------------------------------
void RVB_BulletImpactCallback( const CEffectData &data )
{
	Vector pos = data.m_vOrigin;
	Vector nrm = data.m_vNormal;
	if ( nrm.IsZero() ) nrm = Vector( 0, 0, 1 );
	float s = MAX( data.m_flScale, 0.3f );
	int lvl = RVB_GetEffectsLevel();
	if ( lvl <= 0 ) return;

	byte cr, cg, cb;
	MatSurfaceColor( data.m_nSurfaceProp, cr, cg, cb );

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_bullet_impact" );
	if ( !pEm.IsValid() ) return;
	pEm->SetSortOrigin( pos );

	int count = ( lvl >= 2 ) ? 4 : 2;
	for ( int i = 0; i < count; ++i )
	{
		Vector v = nrm * RandomFloat( 120.0f, 320.0f ) * s + RandomVector( -90.0f, 90.0f ) * s;
		SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", pos + nrm * 2.0f, v,
			RandomFloat( 0.6f, 1.4f ), 150, 0, 8.0f * s, 28.0f * s, cr, cg, cb );
	}
	for ( int i = 0; i < count; ++i )
	{
		const char *fleck = RandomInt( 0, 1 ) ? "effects/fleck_cement1" : "effects/fleck_cement2";
		Vector v = nrm * RandomFloat( 140.0f, 360.0f ) * s + RandomVector( -120.0f, 120.0f ) * s;
		SpawnSimplePuff( pEm.GetObject(), fleck, pos + nrm * 2.0f, v,
			RandomFloat( 0.5f, 1.0f ), 240, 180, 2.0f * s, 1.0f, cr, cg, cb );
	}
}
DECLARE_CLIENT_EFFECT( "rvb_bullet_impact", RVB_BulletImpactCallback );

//-----------------------------------------------------------------------------
// rvb_cannon_blast
//-----------------------------------------------------------------------------
void RVB_CannonBlastCallback( const CEffectData &data )
{
	Vector pos = data.m_vOrigin;
	Vector dir = data.m_vNormal;
	if ( dir.IsZero() ) dir = Vector( 1, 0, 0 );
	dir.NormalizeInPlace();

	float s = MAX( data.m_flScale, 0.3f );
	Vector right, up;
	VectorVectors( dir, right, up );

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_cannon_blast" );
	if ( !pEm.IsValid() ) return;
	pEm->SetSortOrigin( pos );

	// Muzzle fireball + side brake jets
	for ( int i = 0; i < 6; ++i )
	{
		char mname[48];
		Q_snprintf( mname, sizeof( mname ), "effects/muzzleflash%d", RandomInt( 1, 4 ) );
		Vector v = dir * RandomFloat( 220.0f, 650.0f ) * s + RandomVector( -80.0f, 80.0f ) * s;
		SpawnSimplePuff( pEm.GetObject(), mname, pos + dir * 8.0f, v,
			0.12f, 255, 0, 24.0f * s, 48.0f * s, 255, 220, 170 );
	}

	// Smoke ring & muzzle cloud
	int nSmoke = ( RVB_GetEffectsLevel() >= 2 ) ? 16 : 8;
	for ( int i = 0; i < nSmoke; ++i )
	{
		float a = ( (float)i / (float)nSmoke ) * M_PI * 2.0f;
		Vector radial = right * cosf( a ) + up * sinf( a );
		Vector v = dir * RandomFloat( 120.0f, 380.0f ) * s + radial * RandomFloat( 160.0f, 340.0f ) * s;
		SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", pos + dir * 12.0f, v,
			RandomFloat( 1.2f, 2.8f ), 150, 0, 18.0f * s, 85.0f * s, 190, 186, 178 );
	}

	// Dynamic muzzle flash light
	dlight_t *dl = effects->CL_AllocDlight( LIGHT_INDEX_TE_DYNAMIC );
	if ( dl )
	{
		dl->origin = pos + dir * 24.0f;
		dl->color.r = 255;
		dl->color.g = 190;
		dl->color.b = 100;
		dl->radius = 520.0f * s;
		dl->die = gpGlobals->curtime + 0.10f;
		dl->decay = dl->radius * 8.0f;
	}

	// Ground dust kicked up underneath cannon barrel
	trace_t tr;
	UTIL_TraceLine( pos, pos - Vector( 0, 0, 320.0f ), MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
	if ( tr.DidHit() )
	{
		for ( int i = 0; i < 10; ++i )
		{
			float ang = RandomFloat( 0.0f, M_PI * 2.0f );
			Vector out( cosf( ang ), sinf( ang ), 0.15f );
			SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", tr.endpos + Vector( 0, 0, 8.0f ),
				out * RandomFloat( 180.0f, 450.0f ) * s, RandomFloat( 2.0f, 4.0f ), 120, 0, 30.0f * s, 110.0f * s, 160, 148, 130 );
		}
	}
}
DECLARE_CLIENT_EFFECT( "rvb_cannon_blast", RVB_CannonBlastCallback );

//-----------------------------------------------------------------------------
// rvb_impact (physics crash sparks, dirt, wood, light hit)
//-----------------------------------------------------------------------------
void RVB_ImpactCallback( const CEffectData &data )
{
	Vector pos = data.m_vOrigin;
	Vector nrm = data.m_vNormal;
	if ( nrm.IsZero() ) nrm = Vector( 0, 0, 1 );

	float speed = clamp( data.m_flMagnitude, 1.0f, 40.0f );
	float scale = clamp( data.m_flScale, 0.3f, 60.0f );
	int flags = data.m_fFlags; // 1=armored, 2=loose dirt, 4=flesh/ped, 8=wood

	CLocalPlayerFilter filter;
	char snd[96];
	if ( flags & 4 )
	{
		Q_snprintf( snd, sizeof( snd ), "physics/body/body_medium_impact_hard%d.wav", RandomInt( 1, 6 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &pos );
		return;
	}
	else if ( flags & 8 )
	{
		Q_snprintf( snd, sizeof( snd ), "physics/wood/wood_box_impact_hard%d.wav", RandomInt( 1, 6 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &pos );
	}
	else if ( flags & 2 )
	{
		Q_snprintf( snd, sizeof( snd ), "physics/surfaces/sand_impact_bullet%d.wav", RandomInt( 1, 4 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &pos );
	}
	else
	{
		Q_snprintf( snd, sizeof( snd ), "physics/metal/metal_solid_impact_hard%d.wav", RandomInt( 1, 5 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &pos );
	}

	if ( RVB_GetEffectsLevel() <= 0 )
		return;

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_impact" );
	if ( !pEm.IsValid() ) return;
	pEm->SetSortOrigin( pos );

	int nSparks = ( flags & 2 ) ? 0 : clamp( (int)( speed * 0.8f ), 3, 18 );
	for ( int i = 0; i < nSparks; ++i )
	{
		Vector v = nrm * RandomFloat( 60.0f, 260.0f ) + RandomVector( -160.0f, 160.0f );
		SpawnSimplePuff( pEm.GetObject(), "effects/spark", pos + nrm * 2.0f, v,
			RandomFloat( 0.25f, 0.65f ), 255, 0, 2.0f, 0.5f, 255, 210, 140 );
	}

	int nDust = clamp( (int)( speed * 0.4f * MIN( scale, 3.0f ) ), 2, 10 );
	for ( int i = 0; i < nDust; ++i )
	{
		Vector v = nrm * RandomFloat( 30.0f, 120.0f ) + RandomVector( -80.0f, 80.0f );
		SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", pos + nrm * 4.0f, v,
			RandomFloat( 1.0f, 2.2f ), 110, 0, 12.0f, 55.0f, ( flags & 2 ) ? 140 : 170, ( flags & 2 ) ? 120 : 168, ( flags & 2 ) ? 95 : 162 );
	}
}
DECLARE_CLIENT_EFFECT( "rvb_impact", RVB_ImpactCallback );

//-----------------------------------------------------------------------------
// rvb_shell_impact (APFSDS / HEAT / HE-FRAG tank & cannon impacts)
//-----------------------------------------------------------------------------
void RVB_ShellImpactCallback( const CEffectData &data )
{
	Vector pos = data.m_vOrigin;
	Vector nrm = data.m_vNormal;
	if ( nrm.IsZero() ) nrm = Vector( 0, 0, 1 );
	float s = MAX( data.m_flScale, 0.2f );
	int kind = data.m_fFlags; // 1=APFSDS, 2=HEAT, 3=HE
	bool hard = data.m_flRadius > 0.0f;

	CLocalPlayerFilter filter;
	char snd[96];
	Q_snprintf( snd, sizeof( snd ), "ambient/explosions/explode_%d.wav", RandomInt( 1, 4 ) );
	C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &pos );

	if ( kind == 1 && hard )
	{
		Q_snprintf( snd, sizeof( snd ), "physics/metal/metal_box_impact_hard%d.wav", RandomInt( 1, 3 ) );
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, snd, &pos );
	}

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_shell_impact" );
	if ( !pEm.IsValid() ) return;
	pEm->SetSortOrigin( pos );

	int lvl = RVB_GetEffectsLevel();
	int scaleDiv = ( lvl >= 2 ) ? 1 : ( lvl == 1 ? 2 : 4 );

	if ( hard || kind == 2 || kind == 3 )
	{
		int nSparks = ( kind == 1 ? 35 : 24 ) / scaleDiv;
		for ( int i = 0; i < nSparks; ++i )
		{
			Vector v = nrm * RandomFloat( 250.0f, 1100.0f ) * s + RandomVector( -350.0f, 350.0f ) * s;
			SpawnSimplePuff( pEm.GetObject(), "effects/spark", pos + nrm * 3.0f, v,
				RandomFloat( 0.4f, 1.2f ), 255, 0, 3.0f * s, 1.0f, 255, 200, 120 );
		}
	}

	int nFire = ( kind == 1 ? ( hard ? 4 : 0 ) : ( kind == 2 ? 14 : 20 ) ) / scaleDiv;
	for ( int i = 0; i < nFire; ++i )
	{
		char fname[48];
		Q_snprintf( fname, sizeof( fname ), "particles/flamelet%d", RandomInt( 1, 3 ) );
		Vector v = nrm * RandomFloat( 60.0f, 260.0f ) * s + RandomVector( -160.0f, 160.0f ) * s;
		SpawnSimplePuff( pEm.GetObject(), fname, pos + nrm * 8.0f + RandomVector( -18.0f, 18.0f ) * s, v,
			RandomFloat( 0.35f, 0.75f ), 255, 0, 22.0f * s, 72.0f * s, 255, 195, 130 );
	}

	if ( !hard || kind == 3 )
	{
		int nGeyser = ( kind == 3 ? 18 : 12 ) / scaleDiv;
		for ( int i = 0; i < nGeyser; ++i )
		{
			Vector v = nrm * RandomFloat( 450.0f, 1250.0f ) * s + RandomVector( -140.0f, 140.0f ) * s;
			SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", pos + nrm * 6.0f, v,
				RandomFloat( 2.2f, 4.0f ), 190, 0, 26.0f * s, 110.0f * s, 96, 86, 72 );
		}
	}

	int nCloud = ( kind == 3 ? 16 : 10 ) / scaleDiv;
	for ( int i = 0; i < nCloud; ++i )
	{
		Vector v = nrm * RandomFloat( 120.0f, 360.0f ) * s + RandomVector( -220.0f, 220.0f ) * s;
		byte shade = ( kind == 1 ) ? 130 : 75;
		SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", pos + nrm * 15.0f, v,
			RandomFloat( 5.0f, 11.0f ), 180, 0, 42.0f * s, 180.0f * s, shade, shade, shade );
	}

	dlight_t *dl = effects->CL_AllocDlight( LIGHT_INDEX_TE_DYNAMIC + 1 );
	if ( dl )
	{
		dl->origin = pos + nrm * 40.0f;
		dl->color.r = 255;
		dl->color.g = 170;
		dl->color.b = 90;
		dl->radius = ( kind == 3 ? 1100.0f : ( kind == 2 ? 850.0f : 480.0f ) ) * s;
		dl->die = gpGlobals->curtime + ( kind == 1 ? 0.12f : 0.28f );
		dl->decay = dl->radius * 3.5f;
	}
}
DECLARE_CLIENT_EFFECT( "rvb_shell_impact", RVB_ShellImpactCallback );

//-----------------------------------------------------------------------------
// rvb_smokegrenade (client ballistic flight + airburst white-phosphorus screen)
//-----------------------------------------------------------------------------
class C_RVBSmokeGrenadeFX : public C_BaseEntity
{
	DECLARE_CLASS( C_RVBSmokeGrenadeFX, C_BaseEntity );
public:
	Vector m_vecVel;
	float m_flBorn;
	float m_flDuration;

	void Launch( const Vector &origin, const Vector &dir, float range, float dur, const Vector &vehVel )
	{
		SetAbsOrigin( origin );
		float spd = sqrtf( MAX( range, 200.0f ) * 600.0f / 0.77f ) * RandomFloat( 0.93f, 1.07f );
		m_vecVel = dir * spd + vehVel;
		m_flBorn = gpGlobals->curtime;
		m_flDuration = MAX( dur, 5.0f );
		SetNextClientThink( gpGlobals->curtime );
	}

	void Burst( const Vector &pos )
	{
		CLocalPlayerFilter filter;
		C_BaseEntity::EmitSound( filter, SOUND_FROM_WORLD, "weapons/explode3.wav", &pos );

		CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_smokeburst" );
		if ( pEm.IsValid() )
		{
			pEm->SetSortOrigin( pos );
			int lvl = RVB_GetEffectsLevel();
			int n = ( lvl >= 2 ) ? 16 : ( lvl == 1 ? 12 : 8 );
			for ( int k = 0; k < n; ++k )
			{
				Vector p = pos + RandomVector( -38.0f, 38.0f ) + Vector( 0, 0, 20.0f );
				Vector v = RandomVector( -85.0f, 85.0f ) + Vector( 0, 0, RandomFloat( 10.0f, 40.0f ) );
				byte g = (byte)RandomInt( 195, 220 );
				SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", p, v,
					m_flDuration * RandomFloat( 0.85f, 1.1f ), 245, 0, RandomFloat( 55.0f, 80.0f ), RandomFloat( 200.0f, 255.0f ), g, g, g - 6 );
			}
			for ( int k = 0; k < 6; ++k )
			{
				SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", pos, RandomVector( -240.0f, 240.0f ),
					RandomFloat( 1.5f, 2.5f ), 255, 0, 22.0f, 120.0f, 240, 240, 235 );
			}
		}
		Release();
	}

	virtual void ClientThink()
	{
		float dt = gpGlobals->frametime;
		if ( dt <= 0.0f ) dt = 0.015f;
		Vector oldPos = GetAbsOrigin();
		m_vecVel.z -= 600.0f * dt;
		Vector nextPos = oldPos + m_vecVel * dt;

		trace_t tr;
		UTIL_TraceLine( oldPos, nextPos, MASK_SOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );

		CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_smoketrail" );
		if ( pEm.IsValid() )
		{
			pEm->SetSortOrigin( oldPos );
			SpawnSimplePuff( pEm.GetObject(), "particle/particle_smokegrenade", oldPos, vec3_origin,
				0.8f, 120, 0, 4.0f, 18.0f, 220, 220, 220 );
		}

		if ( tr.DidHit() || ( gpGlobals->curtime - m_flBorn ) > 2.2f )
		{
			Burst( tr.DidHit() ? ( tr.endpos + tr.plane.normal * 20.0f ) : nextPos );
			return;
		}

		SetAbsOrigin( nextPos );
		SetNextClientThink( gpGlobals->curtime + 0.015f );
	}
};

void RVB_SmokeGrenadeCallback( const CEffectData &data )
{
	C_RVBSmokeGrenadeFX *pFX = new C_RVBSmokeGrenadeFX;
	if ( pFX && pFX->InitializeAsClientEntity( NULL, RENDER_GROUP_TRANSLUCENT_ENTITY ) )
	{
		Vector vehVel = vec3_origin;
		C_BaseEntity *pVeh = data.GetEntity();
		if ( pVeh )
			vehVel = pVeh->GetAbsVelocity();
		pFX->Launch( data.m_vOrigin, data.m_vNormal, data.m_flMagnitude, data.m_flScale, vehVel );
	}
}
DECLARE_CLIENT_EFFECT( "rvb_smokegrenade", RVB_SmokeGrenadeCallback );

//-----------------------------------------------------------------------------
// rvb_tracer (muzzle-anchored glowing projectile streak)
//-----------------------------------------------------------------------------
void RVB_TracerCallback( const CEffectData &data )
{
	Vector start = data.m_vStart;
	Vector end = data.m_vOrigin;
	Vector dir = end - start;
	float dist = dir.Length();
	if ( dist < 1.0f ) return;

	IMaterial *pMat = materials->FindMaterial( "effects/spark", TEXTURE_GROUP_CLIENT_EFFECTS );
	color32 col;
	col.r = 255; col.g = 220; col.b = 140; col.a = 255;
	float scale = ( data.m_flScale > 0.0f ) ? clamp( data.m_flScale, 1.0f, 6.0f ) : 3.0f;
	FX_DrawLineFade( start, end, scale, pMat, col, clamp( dist * 0.25f, 20.0f, 150.0f ) );
}
DECLARE_CLIENT_EFFECT( "rvb_tracer", RVB_TracerCallback );
