//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Client-side RVB boat implementation.
//
//=============================================================================//
#include "cbase.h"
#include "c_rvb_boat.h"
#include "c_te_effect_dispatch.h"
#include "bone_setup.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"

#include "tier0/memdbgon.h"

IMPLEMENT_CLIENTCLASS_DT( C_RVBBoat, DT_RVBBoat, CRVBBoat )
	RecvPropFloat( RECVINFO( m_flSubmerged ) ),
	RecvPropFloat( RECVINFO( m_flWaterZ ) ),
	RecvPropBool( RECVINFO( m_bFrontLightOn ) ),
	RecvPropBool( RECVINFO( m_bSearchLightOn ) ),
	RecvPropFloat( RECVINFO( m_flSearchLightYaw ) ),
	RecvPropFloat( RECVINFO( m_flSearchLightPitch ) ),
END_RECV_TABLE()

C_RVBBoat::C_RVBBoat()
{
	m_flSubmerged = 0.0f;
	m_flWaterZ = -99999.0f;
	m_bFrontLightOn = false;
	m_bSearchLightOn = false;
	m_flSearchLightYaw = 0.0f;
	m_flSearchLightPitch = 8.0f;
	m_flSteerCL = 0.0f;
	m_flPropRate = 0.0f;
	m_flPropAng = 0.0f;
	m_flNextBoatFX = 0.0f;
	m_flNextSlap = 0.0f;
	m_flLastVZ = 0.0f;
	m_bWasDry = true;
	m_nAbilitySel = 0;
}

C_RVBBoat::~C_RVBBoat()
{
}

void C_RVBBoat::CycleAbilitySel( int delta )
{
	if ( !m_pSpec || m_pSpec->boat.numAbilities <= 0 ) return;
	int n = m_pSpec->boat.numAbilities;
	m_nAbilitySel = ( m_nAbilitySel + delta + n ) % n;
}

void C_RVBBoat::UpdateBoatWaterFX( float dt, const Vector &velLocal, float speedMS )
{
	if ( !m_pSpec || !m_pSpec->boat.enabled ) return;
	float now = gpGlobals->curtime;
	if ( now < m_flNextBoatFX ) return;
	m_flNextBoatFX = now + 0.03f;

	const RVBBoatSpec_t &B = m_pSpec->boat;
	if ( m_flSubmerged < 0.05f || m_flWaterZ < -90000.0f )
	{
		m_bWasDry = true;
		m_flLastVZ = GetAbsVelocity().z * RVB_UNIT;
		return;
	}

	Vector vel = GetAbsVelocity();
	Vector fwd, right;
	AngleVectors( GetAbsAngles(), &fwd, &right, NULL );
	fwd.z = right.z = 0.0f;
	fwd.NormalizeInPlace();
	right.NormalizeInPlace();

	float ahead = velLocal.x * RVB_UNIT;
	float lvl = ( RVB_GetEffectsLevel() >= 2 ) ? 1.0f : 0.5f;
	float vf = clamp( fabsf( ahead ) / MAX( B.maxSpeed, 1.0f ), 0.0f, 1.0f );

	CSmartPtr<CSimpleEmitter> pEm = CSimpleEmitter::Create( "rvb_boat_wake" );
	if ( !pEm.IsValid() ) return;
	pEm->SetSortOrigin( GetAbsOrigin() );

	// Bow spray
	if ( fabsf( ahead ) > 2.5f )
	{
		for ( int s = -1; s <= 1; s += 2 )
		{
			Vector base;
			EntityToWorldSpace( Vector( B.fxBowX, s * B.fxBowY, 0.0f ), &base );
			base.z = m_flWaterZ + 2.0f;
			Vector side = right * (float)(-s);

			int nP = (int)ceilf( 3.0f * vf * lvl + 0.5f );
			for ( int k = 0; k < nP; ++k )
			{
				PMaterialHandle hMat = pEm->GetPMaterial( "particle/particle_smokegrenade" );
				SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hMat, base );
				if ( p )
				{
					p->m_Pos = base + fwd * RandomFloat( -30.0f, 10.0f ) + RandomVector( -6.0f, 6.0f );
					p->m_vecVelocity = side * RandomFloat( 90.0f, 160.0f + ahead * 14.0f ) + Vector( 0, 0, RandomFloat( 40.0f, 70.0f + ahead * 9.0f ) ) + vel * 0.5f;
					p->m_flDieTime = RandomFloat( 0.7f, 1.5f );
					p->m_flLifetime = 0.0f;
					p->m_uchStartAlpha = (byte)( 150.0f * clamp( vf * 1.6f, 0.25f, 1.0f ) );
					p->m_uchEndAlpha = 0;
					p->m_uchStartSize = (byte)RandomInt( 8, 16 );
					p->m_uchEndSize = (byte)MIN( 250.0f, RandomFloat( 40.0f, 80.0f ) * ( 0.5f + vf ) );
					p->m_uchColor[0] = 240; p->m_uchColor[1] = 246; p->m_uchColor[2] = 250;
					p->m_flRoll = RandomFloat( 0.0f, 360.0f );
					p->m_flRollDelta = RandomFloat( -1.0f, 1.0f );
					p->m_iFlags = 0;
				}
			}
		}
	}

	// Transom wake
	if ( fabsf( ahead ) > 1.5f )
	{
		int nW = (int)ceilf( 2.0f * lvl );
		for ( int k = 0; k < nW; ++k )
		{
			Vector wp;
			EntityToWorldSpace( Vector( B.fxSternX + RandomFloat( -10.0f, 10.0f ), RandomFloat( -40.0f, 40.0f ), 0.0f ), &wp );
			wp.z = m_flWaterZ + 1.5f;
			PMaterialHandle hMat = pEm->GetPMaterial( "particle/particle_smokegrenade" );
			SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hMat, wp );
			if ( p )
			{
				p->m_Pos = wp;
				p->m_vecVelocity = right * RandomFloat( -60.0f, 60.0f ) - fwd * RandomFloat( 10.0f, 40.0f );
				p->m_flDieTime = RandomFloat( 3.0f, 5.5f );
				p->m_flLifetime = 0.0f;
				p->m_uchStartAlpha = (byte)( 110.0f * clamp( vf * 1.8f, 0.2f, 1.0f ) );
				p->m_uchEndAlpha = 0;
				p->m_uchStartSize = (byte)RandomInt( 20, 34 );
				p->m_uchEndSize = (byte)RandomInt( 90, 150 );
				p->m_uchColor[0] = 240; p->m_uchColor[1] = 246; p->m_uchColor[2] = 250;
				p->m_flRoll = RandomFloat( 0.0f, 360.0f );
				p->m_flRollDelta = RandomFloat( -0.2f, 0.2f );
				p->m_iFlags = 0;
			}
		}
	}

	// Prop wash
	float thr = m_flThrottle;
	if ( m_bEngineOn && thr > 0.08f )
	{
		Vector pp;
		EntityToWorldSpace( B.propPos, &pp );
		if ( pp.z < m_flWaterZ )
		{
			pp.z = m_flWaterZ + 1.0f;
			Vector back = -fwd * ( m_nGear < 0 ? -1.0f : 1.0f );
			int nPr = (int)ceilf( ( 1.0f + 2.0f * thr ) * lvl );
			for ( int k = 0; k < nPr; ++k )
			{
				PMaterialHandle hMat = pEm->GetPMaterial( "particle/particle_smokegrenade" );
				SimpleParticle *p = (SimpleParticle *)pEm->AddParticle( sizeof( SimpleParticle ), hMat, pp );
				if ( p )
				{
					p->m_Pos = pp + RandomVector( -8.0f, 8.0f );
					p->m_vecVelocity = back * RandomFloat( 80.0f, 120.0f + 260.0f * thr ) + Vector( 0, 0, RandomFloat( 20.0f, 60.0f * thr + 20.0f ) ) + vel * 0.3f;
					p->m_flDieTime = RandomFloat( 1.2f, 2.4f );
					p->m_flLifetime = 0.0f;
					p->m_uchStartAlpha = (byte)( 140.0f * thr );
					p->m_uchEndAlpha = 0;
					p->m_uchStartSize = (byte)RandomInt( 10, 18 );
					p->m_uchEndSize = (byte)RandomInt( 50, 90 );
					p->m_uchColor[0] = 240; p->m_uchColor[1] = 246; p->m_uchColor[2] = 250;
					p->m_flRoll = RandomFloat( 0.0f, 360.0f );
					p->m_flRollDelta = RandomFloat( -1.0f, 1.0f );
					p->m_iFlags = 0;
				}
			}
		}
	}

	// Wave slam splash & slap sound
	float vz = vel.z * RVB_UNIT;
	if ( m_bWasDry || ( m_flLastVZ < -2.5f && vz > m_flLastVZ + 1.5f ) )
	{
		float hit = fabsf( MIN( m_flLastVZ, 0.0f ) );
		if ( hit > 2.5f )
		{
			Vector sp;
			EntityToWorldSpace( Vector( B.fxBowX * 0.5f, 0.0f, 0.0f ), &sp );
			sp.z = m_flWaterZ;
			CEffectData ed;
			ed.m_vOrigin = sp;
			ed.m_vNormal = Vector( 0, 0, 1 );
			ed.m_flScale = clamp( hit * 4.0f, 8.0f, 30.0f );
			DispatchEffect( "watersplash", ed );

			if ( B.numWaterSlapSounds > 0 && now >= m_flNextSlap )
			{
				m_flNextSlap = now + 0.6f;
				const char *slap = B.waterSlapSounds[RandomInt( 0, B.numWaterSlapSounds - 1 )];
				EmitOneShotSound( slap, 85, RandomInt( 95, 108 ), clamp( hit / 6.0f, 0.4f, 1.0f ) );
			}
		}
	}
	m_bWasDry = false;
	m_flLastVZ = vz;
}

void C_RVBBoat::UpdateBoatLightsFX()
{
	if ( !m_pSpec || m_bDestroyed ) return;
	const RVBBoatSpec_t &B = m_pSpec->boat;

	if ( m_bFrontLightOn && B.frontLight.enabled )
	{
		Vector wp, fwd;
		EntityToWorldSpace( B.frontLight.pos, &wp );
		QAngle worldAng;
		matrix3x4_t lm, wm;
		AngleMatrix( QAngle( B.frontLight.pitch, B.frontLight.yaw, 0 ), lm );
		ConcatTransforms( EntityToWorldTransform(), lm, wm );
		MatrixAngles( wm, worldAng );
		AngleVectors( worldAng, &fwd );

		dlight_t *dl = effects->CL_AllocDlight( entindex() + 5000 );
		if ( dl )
		{
			dl->origin = wp + fwd * 80.0f;
			dl->color.r = 255; dl->color.g = 248; dl->color.b = 232;
			dl->radius = 450.0f;
			dl->die = gpGlobals->curtime + 0.08f;
			dl->decay = 1000.0f;
		}
	}

	if ( m_bSearchLightOn && B.searchLight.enabled )
	{
		Vector wp, fwd;
		EntityToWorldSpace( B.searchLight.pos, &wp );
		QAngle worldAng;
		matrix3x4_t lm, wm;
		AngleMatrix( QAngle( m_flSearchLightPitch, m_flSearchLightYaw, 0 ), lm );
		ConcatTransforms( EntityToWorldTransform(), lm, wm );
		MatrixAngles( wm, worldAng );
		AngleVectors( worldAng, &fwd );

		dlight_t *dl = effects->CL_AllocDlight( entindex() + 5001 );
		if ( dl )
		{
			dl->origin = wp + fwd * 120.0f;
			dl->color.r = 255; dl->color.g = 248; dl->color.b = 232;
			dl->radius = 550.0f;
			dl->die = gpGlobals->curtime + 0.08f;
			dl->decay = 1000.0f;
		}
	}
}

void C_RVBBoat::OnVehicleClientThink( float dt, int lod )
{
	if ( !m_pSpec ) return;
	const RVBBoatSpec_t &B = m_pSpec->boat;

	Vector vel = GetAbsVelocity();
	Vector velLocal;
	VectorIRotate( vel, EntityToWorldTransform(), velLocal );
	float speedMS = vel.Length() * RVB_UNIT;

	// Smooth motor/propeller animation
	m_flSteerCL = Lerp( MIN( dt * 12.0f, 1.0f ), m_flSteerCL, m_flSteer );
	float spin = ( m_bEngineOn && !m_bDestroyed ) ? ( (float)m_nEngineRPM * 0.6f * ( m_nGear < 0 ? -1.0f : 1.0f ) ) : 0.0f;
	m_flPropRate = Lerp( MIN( dt * 3.0f, 1.0f ), m_flPropRate, spin );
	m_flPropAng = fmodf( m_flPropAng + m_flPropRate * 6.0f * dt, 360.0f );

	// Water loop layers
	bool wet = ( m_flSubmerged > 0.05f ) && lod <= 2;
	float idle = wet ? clamp( 1.0f - speedMS / 4.0f, 0.0f, 1.0f ) : 0.0f;
	float slow = wet ? clamp( ( speedMS - 1.0f ) / 3.0f, 0.0f, 1.0f ) * clamp( 1.0f - ( speedMS - 9.0f ) / 4.0f, 0.0f, 1.0f ) : 0.0f;
	float fast = wet ? clamp( ( speedMS - 8.0f ) / 5.0f, 0.0f, 1.0f ) : 0.0f;

	LoopSound( "w_idle", B.waterIdleSound, idle > 0.01f, idle * 0.7f, 100.0f, 72 );
	LoopSound( "w_slow", B.waterSlowSound, slow > 0.01f, slow * 0.9f, 92.0f + speedMS * 1.2f, 85 );
	LoopSound( "w_fast", B.waterFastSound, fast > 0.01f, fast * 1.0f, 90.0f + MIN( speedMS, 25.0f ) * 0.8f, 90 );

	if ( lod <= 1 )
	{
		UpdateBoatWaterFX( dt, velLocal, speedMS );
	}
	if ( lod <= 2 )
	{
		UpdateBoatLightsFX();
	}
}

void C_RVBBoat::BuildTransformations( CStudioHdr *pStudioHdr, Vector *pos, Quaternion q[], const matrix3x4_t &cameraTransform, int boneMask, CBoneBitList &boneComputed )
{
	if ( m_pSpec && pStudioHdr )
	{
		const RVBBoatSpec_t &B = m_pSpec->boat;
		int m = LookupBone( "Motor" );
		int p = LookupBone( "Propeller" );
		int w = LookupBone( "SteeringWheel" );
		float speedFrac = clamp( fabsf( GetAbsVelocity().Length() * RVB_UNIT ) / MAX( B.maxSpeed, 1.0f ), 0.0f, 1.0f );
		float deg = m_flSteerCL * B.maxSteer * Lerp( speedFrac, 1.0f, B.steerAtSpeed );
		if ( m >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, m, QAngle( 0, deg, 0 ) );
		if ( w >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, w, QAngle( 0, 0, -m_flSteerCL * B.wheelTurn ) );
		if ( p >= 0 ) RotateBoneLocal( pStudioHdr, pos, q, p, QAngle( 0, 0, m_flPropAng ) );
	}
	BaseClass::BuildTransformations( pStudioHdr, pos, q, cameraTransform, boneMask, boneComputed );
}

void C_RVBBoat::OnVehicleClientDrawTranslucent()
{
	if ( !m_pSpec || m_bDestroyed ) return;
	const RVBBoatSpec_t &B = m_pSpec->boat;

	static CMaterialReference s_GlowMat;
	static CMaterialReference s_BeamMat;
	if ( !s_GlowMat.IsValid() ) s_GlowMat.Init( "sprites/light_glow02_add", TEXTURE_GROUP_CLIENT_EFFECTS );
	if ( !s_BeamMat.IsValid() ) s_BeamMat.Init( "effects/lamp_beam", TEXTURE_GROUP_CLIENT_EFFECTS );
	if ( !s_GlowMat.IsValid() ) return;

	CMatRenderContextPtr pRC( materials );
	auto drawSpotSprite = [&]( const RVBBoatLight_t &L, float pitch, float yaw )
	{
		Vector wp, dir;
		EntityToWorldSpace( L.pos, &wp );
		QAngle worldAng;
		matrix3x4_t lm, wm;
		AngleMatrix( QAngle( pitch, yaw, 0 ), lm );
		ConcatTransforms( EntityToWorldTransform(), lm, wm );
		MatrixAngles( wm, worldAng );
		AngleVectors( worldAng, &dir );

		pRC->Bind( s_GlowMat );
		Vector right = RVB_ViewRight() * 24.0f;
		Vector up = RVB_ViewUp() * 24.0f;
		IMesh *pMesh = pRC->GetDynamicMesh( true );
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_QUADS, 1 );
		Vector corners[4] = { wp - right + up, wp + right + up, wp + right - up, wp - right - up };
		float uvs[4][2] = { {0,0}, {1,0}, {1,1}, {0,1} };
		for ( int k = 0; k < 4; ++k )
		{
			mb.Position3fv( corners[k].Base() );
			mb.TexCoord2f( 0, uvs[k][0], uvs[k][1] );
			mb.Color4ub( 255, 250, 235, 255 );
			mb.AdvanceVertex();
		}
		mb.End();
		pMesh->Draw();
	};

	if ( m_bFrontLightOn && B.frontLight.enabled )
		drawSpotSprite( B.frontLight, B.frontLight.pitch, B.frontLight.yaw );
	if ( m_bSearchLightOn && B.searchLight.enabled )
		drawSpotSprite( B.searchLight, m_flSearchLightPitch, m_flSearchLightYaw );
}
