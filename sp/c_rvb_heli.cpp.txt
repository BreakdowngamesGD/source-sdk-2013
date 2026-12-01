//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side RVB helicopter (C_RVBHeli), flare, and missile
//          acoustics (retarded-time Doppler + blade slap), rotor wash,
//          wreck sparks & smoke plume, and bone animations.
//
//=============================================================================//
#include "cbase.h"
#include "c_rvb_heli.h"
#include "rvb/rvb_weapons_shared.h"
#include "c_te_effect_dispatch.h"
#include "bone_setup.h"
#include "decals.h"
#include "view.h"

#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// C_RVBFlare
//-----------------------------------------------------------------------------
IMPLEMENT_CLIENTCLASS_DT( C_RVBFlare, DT_RVBFlare, CRVBFlare )
END_RECV_TABLE()

C_RVBFlare::C_RVBFlare() : m_flNextTrail( 0.0f ) {}

void C_RVBFlare::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );
	if ( updateType == DATA_UPDATE_CREATED )
		SetNextClientThink( CLIENT_THINK_ALWAYS );
}

void C_RVBFlare::ClientThink()
{
	float now = gpGlobals->curtime;
	dlight_t *dl = effects->CL_AllocDlight( entindex() + 14000 );
	if ( dl )
	{
		dl->origin = GetAbsOrigin();
		dl->color.r = 255; dl->color.g = 210; dl->color.b = 140;
		dl->radius = 450.0f;
		dl->die = now + 0.08f;
		dl->decay = 2000.0f;
	}

	if ( now >= m_flNextTrail && RVB_GetEffectsLevel() > 0 )
	{
		m_flNextTrail = now + 0.03f;
		CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_flare_trail" );
		if ( pEm.IsValid() )
		{
			pEm->SetSortOrigin( GetAbsOrigin() );
			PMaterialHandle hSmoke = pEm->GetPMaterial( "particle/particle_smokegrenade" );
			SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hSmoke, GetAbsOrigin() );
			if ( p )
			{
				p->m_Pos = GetAbsOrigin();
				p->m_vecVelocity = RandomVector( -15.0f, 15.0f ) + Vector( 0, 0, 20.0f );
				p->m_flDieTime = RandomFloat( 1.2f, 2.2f );
				p->m_flLifetime = 0.0f;
				p->m_uchStartAlpha = 180;
				p->m_uchEndAlpha = 0;
				p->m_uchStartSize = 6;
				p->m_uchEndSize = 28;
				p->m_uchColor[0] = 240; p->m_uchColor[1] = 235; p->m_uchColor[2] = 225;
				p->m_flRoll = RandomFloat( 0.0f, 360.0f );
				p->m_flRollDelta = RandomFloat( -1.0f, 1.0f );
				p->m_iFlags = 0;
			}
		}
	}
}

//-----------------------------------------------------------------------------
// C_RVBMissile
//-----------------------------------------------------------------------------
IMPLEMENT_CLIENTCLASS_DT( C_RVBMissile, DT_RVBMissile, CRVBMissile )
	RecvPropBool( RECVINFO( m_bGuided ) ),
END_RECV_TABLE()

C_RVBMissile::C_RVBMissile() : m_bGuided( false ), m_flNextTrail( 0.0f ) {}

void C_RVBMissile::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );
	if ( updateType == DATA_UPDATE_CREATED )
		SetNextClientThink( CLIENT_THINK_ALWAYS );
}

void C_RVBMissile::ClientThink()
{
	float now = gpGlobals->curtime;
	if ( now < m_flNextTrail || RVB_GetEffectsLevel() <= 0 )
		return;
	m_flNextTrail = now + 0.02f;

	Vector fwd;
	AngleVectors( GetAbsAngles(), &fwd );
	Vector tail = GetAbsOrigin() - fwd * 14.0f;

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_missile_trail" );
	if ( pEm.IsValid() )
	{
		pEm->SetSortOrigin( tail );
		PMaterialHandle hSmoke = pEm->GetPMaterial( "particle/particle_smokegrenade" );
		SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hSmoke, tail );
		if ( p )
		{
			p->m_Pos = tail;
			p->m_vecVelocity = -fwd * 60.0f + RandomVector( -12.0f, 12.0f );
			p->m_flDieTime = RandomFloat( 0.6f, 1.2f );
			p->m_flLifetime = 0.0f;
			p->m_uchStartAlpha = 140;
			p->m_uchEndAlpha = 0;
			p->m_uchStartSize = 5;
			p->m_uchEndSize = 24;
			p->m_uchColor[0] = 220; p->m_uchColor[1] = 220; p->m_uchColor[2] = 215;
			p->m_flRoll = RandomFloat( 0.0f, 360.0f );
			p->m_flRollDelta = RandomFloat( -1.0f, 1.0f );
			p->m_iFlags = 0;
		}
	}
}

//-----------------------------------------------------------------------------
// C_RVBHeli
//-----------------------------------------------------------------------------
IMPLEMENT_CLIENTCLASS_DT( C_RVBHeli, DT_RVBHeli, CRVBHeli )
	RecvPropFloat( RECVINFO( m_flRotorFrac ) ),
	RecvPropFloat( RECVINFO( m_flCollective ) ),
	RecvPropFloat( RECVINFO( m_flPedal ) ),
	RecvPropFloat( RECVINFO( m_flStickP ) ),
	RecvPropFloat( RECVINFO( m_flStickR ) ),
	RecvPropBool( RECVINFO( m_bRotorBroken ) ),
	RecvPropBool( RECVINFO( m_bTailBroken ) ),
	RecvPropBool( RECVINFO( m_bNavLightsOn ) ),
	RecvPropBool( RECVINFO( m_bSpotlightOn ) ),
	RecvPropBool( RECVINFO( m_bRampOpen ) ),
	RecvPropBool( RECVINFO( m_bGearUp ) ),
	RecvPropBool( RECVINFO( m_bGunFiring ) ),
	RecvPropInt( RECVINFO( m_nFlaresLeft ) ),
	RecvPropArray3(RECVINFO_ARRAY(m_nAbilityAmmo), RecvPropInt(RECVINFO(m_nAbilityAmmo[0]))),
	RecvPropArray3(RECVINFO_ARRAY(m_flAbilityReload), RecvPropFloat(RECVINFO(m_flAbilityReload[0]))),
END_RECV_TABLE()

C_RVBHeli::C_RVBHeli()
{
	m_flRotorFrac = 0.0f;
	m_flCollective = 0.0f;
	m_flPedal = 0.0f;
	m_flStickP = 0.0f;
	m_flStickR = 0.0f;
	m_bRotorBroken = false;
	m_bTailBroken = false;
	m_bNavLightsOn = false;
	m_bSpotlightOn = false;
	m_bRampOpen = false;
	m_bGearUp = false;
	m_bGunFiring = false;
	m_nFlaresLeft = 0;
	m_flRotorAng = 0.0f;
	m_flTailAng = 0.0f;
	m_flBarrelRate = 0.0f;
	m_flBarrelAng = 0.0f;
	m_flGearFrac = 0.0f;
	m_flRampFrac = 0.0f;
	m_flNextWash = 0.0f;
	m_flNextPlume = 0.0f;
	m_flNextSpark = 0.0f;
	m_flNextGunFX = 0.0f;
	m_flEnvAtten = 0.0f;
	m_bHeardOn = false;
	m_nAbilitySel = 0;
	for ( int i = 0; i < RVB_MAX_HELI_ABILITIES; ++i )
	{
		m_nAbilityAmmo[i] = 0;
		m_flAbilityReload[i] = 0.0f;
	}
}

C_RVBHeli::~C_RVBHeli()
{
}

void C_RVBHeli::CycleAbilitySel( int delta )
{
	if ( !m_pSpec || m_pSpec->heli.numAbilities <= 0 ) return;
	int n = m_pSpec->heli.numAbilities;
	m_nAbilitySel = ( m_nAbilitySel + delta + n ) % n;
}

int C_RVBHeli::GetGunnerHUDWeaponIndex( int seatIdx ) const
{
	if ( !m_pSpec ) return -1;
	if ( seatIdx == 1 && m_pSpec->heli.numAbilities > 0 )
	{
		const RVBHeliAbilitySpec_t &ab = m_pSpec->heli.abilities[m_nAbilitySel];
		if ( ab.kind == RVB_HABILITY_TURRET )
		{
			return RVB_FindWeaponForSeat( *m_pSpec, ab.seat > 0 ? ab.seat : 1, false );
		}
		return -1;
	}
	return RVB_FindWeaponForSeat( *m_pSpec, seatIdx, false );
}

const char *C_RVBHeli::GetGunnerHintOverride( int seatIdx, int weaponIdx ) const
{
	if ( seatIdx == 1 )
		return "LMB fire   ALT look to aim   RMB zoom   WHEEL weapon";
	return NULL;
}

void C_RVBHeli::RecordHistory( float now )
{
	RVBHeliHistPoint_t pt;
	pt.t = now;
	pt.pos = GetAbsOrigin();
	pt.vel = GetAbsVelocity();
	pt.rotorFrac = m_flRotorFrac;
	pt.collective = m_flCollective;
	pt.slip = clamp( fabsf( m_flStickP ) + fabsf( m_flStickR ), 0.0f, 1.5f );
	m_History.AddToTail( pt );

	while ( m_History.Count() > 160 )
		m_History.Remove( 0 );
}

bool C_RVBHeli::EvaluateRetarded( float now, Vector &outVel, float &outRf, float &outColl, float &outSlip, float &outDist ) const
{
	Vector ear = MainViewOrigin();
	outDist = ear.DistTo( GetAbsOrigin() );
	if ( m_History.Count() <= 0 )
	{
		outVel = GetAbsVelocity();
		outRf = m_flRotorFrac;
		outColl = m_flCollective;
		outSlip = 0.0f;
		return false;
	}

	float delay = clamp( ( outDist * RVB_UNIT ) / 340.0f, 0.0f, 3.0f );
	float targetT = now - delay;

	const RVBHeliHistPoint_t *pBest = &m_History[0];
	for ( int i = 0; i < m_History.Count(); ++i )
	{
		if ( m_History[i].t <= targetT )
			pBest = &m_History[i];
		else
			break;
	}
	outVel = pBest->vel;
	outRf = pBest->rotorFrac;
	outColl = pBest->collective;
	outSlip = pBest->slip;
	outDist = ear.DistTo( pBest->pos );
	return true;
}

static float HeliFade( float distMeters, float inA, float inB, float outA, float outB )
{
	float f = 1.0f;
	if ( inB > inA ) f = MIN( f, clamp( ( distMeters - inA ) / ( inB - inA ), 0.0f, 1.0f ) );
	if ( outB > outA ) f = MIN( f, clamp( ( outB - distMeters ) / ( outB - outA ), 0.0f, 1.0f ) );
	return f;
}

void C_RVBHeli::UpdateHeliSound( float now, float dt )
{
	if ( !m_pSpec ) return;
	const RVBHeliSpec_t &H = m_pSpec->heli;
	C_BasePlayer *pLP = C_BasePlayer::GetLocalPlayer();
	bool inside = ( RVB_GetClientPlayerVehicle( pLP ) == this );

	Vector retVel;
	float retRf, retColl, retSlip, retDistUnits;
	EvaluateRetarded( now, retVel, retRf, retColl, retSlip, retDistUnits );

	float distM = retDistUnits * RVB_UNIT;
	Vector toEar = MainViewOrigin() - GetAbsOrigin();
	toEar.NormalizeInPlace();
	float vToward = retVel.Dot( toEar ) * RVB_UNIT;
	float doppler = inside ? 1.0f : clamp( 340.0f / MAX( 340.0f - vToward, 120.0f ), 0.65f, 1.45f );

	bool active = ( retRf > 0.01f && !m_bDestroyed );
	float rpmPitch = clamp( 0.45f + 0.55f * retRf, 0.35f, 1.15f ) * doppler * ( 1.0f + 0.05f * retColl );
	float distAtten = inside ? 1.0f : clamp( H.refDist / MAX( H.refDist + distM * H.falloff, 1.0f ), 0.02f, 1.0f );

	if ( inside && H.numIntSounds > 0 )
	{
		for ( int i = 0; i < H.numExtSounds; ++i )
		{
			char key[32]; Q_snprintf( key, sizeof( key ), "hext%d", i );
			KillLoop( key );
		}
		for ( int i = 0; i < H.numIntSounds; ++i )
		{
			const RVBHeliSoundLayer_t &l = H.intSounds[i];
			char key[32]; Q_snprintf( key, sizeof( key ), "hint%d", i );
			LoopSound( key, l.sound, active, l.vol * retRf, 100.0f * rpmPitch, 85 );
		}
	}
	else
	{
		for ( int i = 0; i < H.numIntSounds; ++i )
		{
			char key[32]; Q_snprintf( key, sizeof( key ), "hint%d", i );
			KillLoop( key );
		}
		for ( int i = 0; i < H.numExtSounds; ++i )
		{
			const RVBHeliSoundLayer_t &l = H.extSounds[i];
			float f = HeliFade( distM, l.fadeInA, l.fadeInB, l.fadeOutA, l.fadeOutB );
			float vol = f * l.vol * distAtten * clamp( retRf * 1.4f, 0.0f, 1.0f ) * ( 0.8f + 0.25f * retColl + 0.2f * retSlip );
			char key[32]; Q_snprintf( key, sizeof( key ), "hext%d", i );
			LoopSound( key, l.sound, active, vol, 100.0f * rpmPitch, 110 );
		}
	}
}

void C_RVBHeli::UpdateRotorWash( float now, int lod )
{
	if ( !m_pSpec || lod > 1 || RVB_GetEffectsLevel() <= 0 || m_flRotorFrac < 0.5f || now < m_flNextWash )
		return;
	m_flNextWash = now + ( RVB_GetEffectsLevel() >= 2 ? 0.025f : 0.06f );

	Vector lp; QAngle la;
	Vector hubLocal = AttachmentLocalClient( "rotor", lp, la ) ? lp : Vector( 0, 0, 90.0f );
	Vector hub;
	EntityToWorldSpace( hubLocal, &hub );

	trace_t tr;
	UTIL_TraceLine( hub, hub - Vector( 0, 0, 2400.0f ), MASK_SOLID_BRUSHONLY | CONTENTS_WATER, this, COLLISION_GROUP_NONE, &tr );
	if ( !tr.DidHit() ) return;

	float h = ( hub.z - tr.endpos.z ) * RVB_UNIT;
	float strength = clamp( 1.25f - h / 45.0f, 0.0f, 1.0f ) * ( 0.55f + 0.45f * m_flCollective ) * m_flRotorFrac;
	if ( strength < 0.05f ) return;

	bool water = ( UTIL_PointContents( tr.endpos + Vector( 0, 0, 2.0f ) ) & CONTENTS_WATER ) != 0 || ( tr.surface.surfaceProps == CHAR_TEX_SLOSH );
	const RVBSurfaceDef_t *sd = RVB_GetSurfaceDef( tr.surface.surfaceProps );
	byte r = water ? 220 : (byte)sd->dustR;
	byte g = water ? 225 : (byte)sd->dustG;
	byte b = water ? 230 : (byte)sd->dustB;
	byte alpha = (byte)( ( ( sd->loose || water ) ? 200.0f : 110.0f ) * strength );

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_rotor_wash" );
	if ( !pEm.IsValid() ) return;
	pEm->SetSortOrigin( tr.endpos );
	PMaterialHandle hSmoke = pEm->GetPMaterial( "particle/particle_smokegrenade" );

	int count = (int)ceilf( 9.0f * strength );
	for ( int k = 0; k < count; ++k )
	{
		float a = RandomFloat( 0.0f, M_PI * 2.0f );
		Vector dirv( cosf( a ), sinf( a ), 0.0f );
		Vector ppos = tr.endpos + dirv * RandomFloat( 40.0f, 320.0f ) + Vector( 0, 0, 12.0f );
		SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hSmoke, ppos );
		if ( p )
		{
			p->m_Pos = ppos;
			p->m_vecVelocity = dirv * RandomFloat( 700.0f, 1400.0f ) * ( 0.4f + 0.6f * strength ) + Vector( 0, 0, RandomFloat( 30.0f, 160.0f ) );
			p->m_flDieTime = RandomFloat( 1.6f, 3.6f );
			p->m_flLifetime = 0.0f;
			p->m_uchStartAlpha = alpha;
			p->m_uchEndAlpha = 0;
			p->m_uchStartSize = (byte)RandomInt( 50, 100 );
			p->m_uchEndSize = (byte)RandomInt( 200, 255 );
			p->m_uchColor[0] = r; p->m_uchColor[1] = g; p->m_uchColor[2] = b;
			p->m_flRoll = RandomFloat( 0.0f, 360.0f );
			p->m_flRollDelta = RandomFloat( -1.0f, 1.0f );
			p->m_iFlags = 0;
		}
	}
}

void C_RVBHeli::UpdateWreckFX( float now, int lod )
{
	if ( !m_bRotorBroken || lod > 2 ) return;

	Vector lp; QAngle la;
	Vector epos;
	EntityToWorldSpace( AttachmentLocalClient( "engine", lp, la ) ? lp : Vector( 0, 0, 80.0f ), &epos );

	if ( now >= m_flNextPlume )
	{
		m_flNextPlume = now + ( lod == 0 ? 0.04f : 0.1f );
		CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_wreck_plume" );
		if ( pEm.IsValid() )
		{
			pEm->SetSortOrigin( epos );
			PMaterialHandle hSmoke = pEm->GetPMaterial( "particle/particle_smokegrenade" );
			for ( int k = 0; k < 2; ++k )
			{
				SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hSmoke, epos );
				if ( p )
				{
					byte c = (byte)RandomInt( 12, 30 );
					p->m_Pos = epos + RandomVector( -12.0f, 12.0f );
					p->m_vecVelocity = Vector( 0, 0, RandomFloat( 220.0f, 320.0f ) ) + RandomVector( -40.0f, 40.0f );
					p->m_flDieTime = RandomFloat( 7.0f, 11.0f );
					p->m_flLifetime = 0.0f;
					p->m_uchStartAlpha = 235;
					p->m_uchEndAlpha = 0;
					p->m_uchStartSize = (byte)RandomInt( 30, 55 );
					p->m_uchEndSize = 255;
					p->m_uchColor[0] = p->m_uchColor[1] = p->m_uchColor[2] = c;
					p->m_flRoll = RandomFloat( 0.0f, 360.0f );
					p->m_flRollDelta = RandomFloat( -0.4f, 0.4f );
					p->m_iFlags = 0;
				}
			}
		}
	}

	if ( now >= m_flNextSpark )
	{
		m_flNextSpark = now + RandomFloat( 0.25f, 0.9f );
		Vector sp;
		EntityToWorldSpace( Vector( RandomFloat( -140.0f, 45.0f ), RandomFloat( -18.0f, 18.0f ), RandomFloat( 20.0f, 75.0f ) ), &sp );
		CEffectData ed;
		ed.m_vOrigin = sp;
		ed.m_vNormal = RandomVector( -1.0f, 1.0f ).Normalized();
		ed.m_flMagnitude = 2.0f;
		ed.m_flScale = 1.5f;
		DispatchEffect( "Sparks", ed );
	}
}

void C_RVBHeli::UpdateHeliWeaponFX( float dt, int lod )
{
	if ( !m_pSpec ) return;
	bool firing = m_bGunFiring && !m_bDestroyed;
	m_flBarrelRate = RVB_Approach( m_flBarrelRate, firing ? 2400.0f : 0.0f, dt * ( firing ? 9000.0f : 1500.0f ) );
	m_flBarrelAng = fmodf( m_flBarrelAng + m_flBarrelRate * dt, 360.0f );

	if ( firing && lod <= 1 && gpGlobals->curtime >= m_flNextGunFX )
	{
		m_flNextGunFX = gpGlobals->curtime + 0.05f;
		Vector lp; QAngle la;
		if ( AttachmentLocalClient( "muzzle", lp, la ) || AttachmentLocalClient( "gun_L", lp, la ) )
		{
			Vector wp, fwd;
			EntityToWorldSpace( lp, &wp );
			AngleVectors( GetAbsAngles(), &fwd );
			dlight_t *dl = effects->CL_AllocDlight( entindex() + 12288 );
			if ( dl )
			{
				dl->origin = wp + fwd * 8.0f;
				dl->color.r = 255; dl->color.g = 190; dl->color.b = 110;
				dl->radius = 220.0f;
				dl->die = gpGlobals->curtime + 0.05f;
				dl->decay = 3000.0f;
			}
		}
	}
}

void C_RVBHeli::OnVehicleClientThink( float dt, int lod )
{
	if ( !m_pSpec ) return;
	float now = gpGlobals->curtime;
	RecordHistory( now );

	const RVBHeliSpec_t &H = m_pSpec->heli;
	m_flRotorAng = fmodf( m_flRotorAng + H.rotorRPM * m_flRotorFrac * 6.0f * dt, 360.0f );
	m_flTailAng = fmodf( m_flTailAng + H.tailRPM * m_flRotorFrac * 6.0f * dt, 360.0f );
	m_flGearFrac = RVB_Approach( m_flGearFrac, m_bGearUp ? 1.0f : 0.0f, dt * 0.5f );
	m_flRampFrac = RVB_Approach( m_flRampFrac, m_bRampOpen ? 1.0f : 0.0f, dt * 0.25f );

	UpdateHeliSound( now, dt );
	if ( lod <= 2 )
	{
		UpdateRotorWash( now, lod );
		UpdateWreckFX( now, lod );
		UpdateHeliWeaponFX( dt, lod );

		if ( m_bSpotlightOn && !m_bDestroyed && H.spotlight.enabled )
		{
			Vector wp, fwd;
			EntityToWorldSpace( H.spotlight.pos, &wp );
			QAngle worldAng;
			matrix3x4_t lm, wm;
			AngleMatrix( QAngle( H.spotlight.pitch, H.spotlight.yaw, 0 ), lm );
			ConcatTransforms( EntityToWorldTransform(), lm, wm );
			MatrixAngles( wm, worldAng );
			AngleVectors( worldAng, &fwd );

			dlight_t *dl = effects->CL_AllocDlight( entindex() + 5002 );
			if ( dl )
			{
				dl->origin = wp + fwd * 120.0f;
				dl->color.r = 255; dl->color.g = 248; dl->color.b = 232;
				dl->radius = 520.0f;
				dl->die = now + 0.08f;
				dl->decay = 1000.0f;
			}
		}
	}
}

void C_RVBHeli::BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed )
{
	if ( m_pSpec && pStudioHdr )
	{
		static const char *s_MainRotors[] = { "main_rotor", "rotor_main", "rotor", "MainRotor" };
		for ( int i = 0; i < ARRAYSIZE( s_MainRotors ); ++i )
		{
			int b = LookupBone( s_MainRotors[i] );
			if ( b >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, b, QAngle( 0, m_flRotorAng, 0 ) );
		}
		static const char *s_TailRotors[] = { "tail_rotor", "rotor_tail", "TailRotor" };
		if ( !m_bTailBroken )
		{
			for ( int i = 0; i < ARRAYSIZE( s_TailRotors ); ++i )
			{
				int b = LookupBone( s_TailRotors[i] );
				if ( b >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, b, QAngle( m_flTailAng, 0, 0 ) );
			}
		}
		int gb = LookupBone( "barrel" );
		if ( gb >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, gb, QAngle( 0, 0, m_flBarrelAng ) );
	}
	BaseClass::BuildTransformations( pStudioHdr, pos, q, cameraTransform, boneMask, boneComputed );
}

void C_RVBHeli::OnVehicleClientDrawTranslucent()
{
	if ( !m_pSpec || m_bDestroyed ) return;
	const RVBHeliSpec_t &H = m_pSpec->heli;

	static CMaterialReference s_GlowMat;
	if ( !s_GlowMat.IsValid() )
		s_GlowMat.Init( "sprites/light_glow02_add", TEXTURE_GROUP_CLIENT_EFFECTS );
	if ( !s_GlowMat.IsValid() ) return;

	CMatRenderContextPtr pRC( materials );
	pRC->Bind( s_GlowMat );

	float now = gpGlobals->curtime;
	if ( m_bNavLightsOn )
	{
		for ( int i = 0; i < H.numNavLights; ++i )
		{
			const RVBNavLightSpec_t &nl = H.navLights[i];
			bool on = true;
			if ( nl.kind && !Q_stricmp( nl.kind, "beacon" ) )
				on = fmodf( now * 1.1f + i * 0.37f, 1.0f ) < 0.14f;
			else if ( nl.kind && !Q_stricmp( nl.kind, "strobe" ) )
			{
				float t = fmodf( now * 0.8f + i * 0.21f, 1.0f );
				on = ( t < 0.04f || ( t > 0.12f && t < 0.16f ) );
			}
			if ( !on ) continue;

			float sz = ( nl.kind && !Q_stricmp( nl.kind, "strobe" ) ) ? 90.0f : ( ( nl.kind && !Q_stricmp( nl.kind, "beacon" ) ) ? 70.0f : 34.0f );
			Vector wp; EntityToWorldSpace( nl.pos, &wp );
			Vector right = RVB_ViewRight() * ( sz * 0.5f );
			Vector up = RVB_ViewUp() * ( sz * 0.5f );
			IMesh *pMesh = pRC->GetDynamicMesh( true );
			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_QUADS, 1 );
			Vector corners[4] = { wp - right + up, wp + right + up, wp + right - up, wp - right - up };
			float uvs[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
			for ( int k = 0; k < 4; ++k )
			{
				mb.Position3fv( corners[k].Base() );
				mb.TexCoord2f( 0, uvs[k][0], uvs[k][1] );
				mb.Color4ub( nl.color.r(), nl.color.g(), nl.color.b(), 255 );
				mb.AdvanceVertex();
			}
			mb.End();
			pMesh->Draw();
		}
	}
}
