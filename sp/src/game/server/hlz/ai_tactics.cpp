//=============================================================================//
// Purpose: Asymmetric Tactical AI Controller & Squad Coordinator (Navmesh-Only)
//          Implements six distinct doctrines using Detour & g_EZ2NavMeshManager:
//            1. TACTICS_DOCTRINE_SOLDAT
//            2. TACTICS_DOCTRINE_REBEL
//            3. TACTICS_DOCTRINE_REFUGEE
//            4. TACTICS_DOCTRINE_COMBINE_OVERWATCH
//            5. TACTICS_DOCTRINE_IRG
//            6. TACTICS_DOCTRINE_USMC
//=============================================================================//

#include "cbase.h"
#include "ai_tactics.h"
#include "../ai_basenpc.h"
#include "ai_squad.h"
#include "ai_memory.h"
#include "ai_navigator.h"
#include "ai_behavior_follow.h"
#include "ai_route.h"
#include "ai_senses.h"
#include "soundent.h"
#include "basecombatweapon.h"
#include "NavMeshManager.h"
#include "NavMeshCover.h"
#include "NavMeshDynamic.h"
#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "ndebugoverlay.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar ez2_tactics_enable( "ez2_tactics_enable", "1", FCVAR_NONE, "Enable asymmetric navmesh-driven tactical combat doctrines." );
ConVar ez2_tactics_debug( "ez2_tactics_debug", "0", FCVAR_NONE, "Draw 3D tactical navmesh cover, flank, suppression, and escort overlays." );
ConVar hlz_ai_debug( "hlz_ai_debug", "0", FCVAR_NONE, "Draw 3D HLZ tactical doctrine overlays (alias/companion to ez2_tactics_debug)." );
ConVar ez2_tactics_flank_min_angle( "ez2_tactics_flank_min_angle", "55", FCVAR_NONE, "Minimum angular deviation (degrees) from enemy view for flank evaluation." );
ConVar ez2_tactics_doctrine_override( "ez2_tactics_doctrine_override", "-1", FCVAR_NONE, "-1 = per-NPC doctrine, 0 = vanilla none, 1 = soldat, 2 = rebel, 3 = refugee, 4 = combine_overwatch, 5 = irg, 6 = usmc." );

CEZ2_TacticsSquadCoordinator g_EZ2TacticsCoordinator;

//-----------------------------------------------------------------------------
// Coordinate & Navmesh Helpers (Zero CAI_Network / Zero CAI_Hint)
//-----------------------------------------------------------------------------
namespace
{
	inline void SourceToDetour( const Vector &in, float out[3] )
	{
		out[0] = in.x;
		out[1] = in.z;
		out[2] = -in.y;
	}

	inline void DetourToSource( const float in[3], Vector &out )
	{
		out.x = in[0];
		out.y = -in[2];
		out.z = in[1];
	}

	inline Vector SafeNormalized( const Vector &in )
	{
		Vector out = in;
		if ( VectorNormalize( out ) < 0.0001f )
			return vec3_origin;
		return out;
	}

	void GetNavMeshAndQuery( CAI_BaseNPC *pNPC, dtNavMesh *&outMesh, dtNavMeshQuery *&outQuery )
	{
		outMesh = NULL;
		outQuery = NULL;
		if ( !g_EZ2NavMeshManager.IsReady() )
			return;

		EZ2_NavHull_t hull = pNPC ? CEZ2_NavMeshManager::HullTypeToNavHull( pNPC->GetHullType() ) : EZ2_NAV_HULL_MEDIUM;
		outMesh = g_EZ2NavMeshManager.GetNavMesh( hull );
		outQuery = g_EZ2NavMeshManager.GetNavMeshQuery( hull );
		if ( !outMesh || !outQuery )
		{
			outMesh = g_EZ2NavMeshManager.GetNavMesh( EZ2_NAV_HULL_MEDIUM );
			outQuery = g_EZ2NavMeshManager.GetNavMeshQuery( EZ2_NAV_HULL_MEDIUM );
		}
	}

	Vector GetEnemyEyePos( CBaseEntity *pEnemy )
	{
		if ( !pEnemy )
			return vec3_origin;
		return pEnemy->EyePosition();
	}

	Vector GetEnemyForwardFlat( CBaseEntity *pEnemy )
	{
		if ( !pEnemy )
			return Vector( 1, 0, 0 );

		Vector fwd;
		pEnemy->GetVectors( &fwd, NULL, NULL );
		fwd.z = 0.0f;
		if ( VectorNormalize( fwd ) < 0.01f )
			fwd = Vector( 1, 0, 0 );
		return fwd;
	}

	bool SnapFloorWorld( const Vector &vecPos, Vector &outFloor )
	{
		trace_t tr;
		UTIL_TraceLine( vecPos + Vector( 0, 0, 28.0f ), vecPos - Vector( 0, 0, 72.0f ), MASK_NPCSOLID_BRUSHONLY, NULL, COLLISION_GROUP_NONE, &tr );
		if ( !tr.startsolid && tr.DidHit() )
		{
			outFloor = tr.endpos + Vector( 0, 0, 2.0f );
			return true;
		}
		outFloor = vecPos;
		return false;
	}

	// Collect walkable candidate floor points from Detour polygons within radius
	void SampleNavPolysInRadius(
		CAI_BaseNPC *pNPC,
		const Vector &vecCenter,
		float flRadius,
		std::vector<Vector> &outPoints,
		int maxPoints = 64 )
	{
		outPoints.clear();

		dtNavMesh *pMesh = NULL;
		dtNavMeshQuery *pQuery = NULL;
		GetNavMeshAndQuery( pNPC, pMesh, pQuery );
		if ( !pMesh || !pQuery )
			return;

		float dCenter[3], dNearest[3];
		SourceToDetour( vecCenter, dCenter );
		const float ext[3] = { 96.0f, 128.0f, 96.0f };

		const int caps = pNPC ? pNPC->CapabilitiesGet() : bits_CAP_DOORS_GROUP;
		CEZ2_NavFilter filter( (caps & bits_CAP_DOORS_GROUP) != 0, pNPC && (caps & bits_CAP_MOVE_JUMP), pNPC, pNPC && (caps & bits_CAP_MOVE_CLIMB) );

		dtPolyRef startRef = 0;
		if ( dtStatusFailed( pQuery->findNearestPoly( dCenter, ext, &filter, &startRef, dNearest ) ) || !startRef )
			return;

		static const int MAX_CIRCLE_POLYS = 96;
		dtPolyRef refs[MAX_CIRCLE_POLYS];
		dtPolyRef parents[MAX_CIRCLE_POLYS];
		float costs[MAX_CIRCLE_POLYS];
		int nPolys = 0;

		if ( dtStatusFailed( pQuery->findPolysAroundCircle( startRef, dNearest, flRadius, &filter, refs, parents, costs, &nPolys, MAX_CIRCLE_POLYS ) ) || nPolys <= 0 )
			return;

		int step = MAX( 1, nPolys / MAX( 1, maxPoints ) );
		for ( int i = 0; i < nPolys && (int)outPoints.size() < maxPoints; i += step )
		{
			const dtMeshTile *pTile = NULL;
			const dtPoly *pPoly = NULL;
			if ( dtStatusFailed( pMesh->getTileAndPolyByRef( refs[i], &pTile, &pPoly ) ) || !pTile || !pPoly )
				continue;
			if ( pPoly->getType() != DT_POLYTYPE_GROUND || pPoly->vertCount <= 0 )
				continue;

			float dSum[3] = { 0.0f, 0.0f, 0.0f };
			for ( int v = 0; v < pPoly->vertCount; ++v )
			{
				const float *pv = &pTile->verts[pPoly->verts[v] * 3];
				dSum[0] += pv[0];
				dSum[1] += pv[1];
				dSum[2] += pv[2];
			}
			float inv = 1.0f / (float)pPoly->vertCount;
			dSum[0] *= inv;
			dSum[1] *= inv;
			dSum[2] *= inv;

			Vector vecCand;
			DetourToSource( dSum, vecCand );
			Vector vecFloor;
			if ( SnapFloorWorld( vecCand, vecFloor ) )
				outPoints.push_back( vecFloor );
		}
	}

	bool HasClearTraceMask( const Vector &vecStart, const Vector &vecEnd, CBaseEntity *pIgnore1 = NULL, CBaseEntity *pIgnore2 = NULL )
	{
		trace_t tr;
		CTraceFilterSimple filter( pIgnore1, COLLISION_GROUP_NONE );
		UTIL_TraceLine( vecStart, vecEnd, MASK_SHOT_HULL, &filter, &tr );
		if ( tr.fraction >= 1.0f )
			return true;
		if ( pIgnore2 && tr.m_pEnt == pIgnore2 )
			return true;
		return false;
	}

	bool IsOccludedShotHull( const Vector &vecStart, const Vector &vecEnd, CBaseEntity *pIgnore1 = NULL, CBaseEntity *pIgnore2 = NULL )
	{
		return !HasClearTraceMask( vecStart, vecEnd, pIgnore1, pIgnore2 );
	}

	float ThreatWeightForEntity( CBaseEntity *pEnt )
	{
		if ( !pEnt || !pEnt->IsAlive() )
			return 0.0f;

		if ( pEnt->IsPlayer() )
			return 2.5f;

		if ( FClassnameIs( pEnt, "npc_t72" ) || FClassnameIs( pEnt, "npc_strider" ) || FClassnameIs( pEnt, "npc_combinegunship" ) )
			return 4.0f;

		CAI_BaseNPC *pNPC = pEnt->MyNPCPointer();
		if ( pNPC )
		{
			CBaseCombatWeapon *pWep = pNPC->GetActiveWeapon();
			if ( pWep )
			{
				if ( FClassnameIs( pWep, "weapon_rpg" ) || FClassnameIs( pWep, "weapon_ins_rpg7" ) ||
					 FClassnameIs( pWep, "weapon_ar2" ) || FClassnameIs( pWep, "weapon_shotgun" ) ||
					 FClassnameIs( pWep, "weapon_ins_m249" ) || FClassnameIs( pWep, "weapon_ins_rpk" ) ||
					 FClassnameIs( pWep, "weapon_ins_m1014" ) || FClassnameIs( pWep, "weapon_ins_toz" ) ||
					 FClassnameIs( pWep, "weapon_ins_svd" ) || FClassnameIs( pWep, "weapon_ins_l42a1" ) ||
					 FClassnameIs( pWep, "weapon_ins_m14" ) || FClassnameIs( pWep, "weapon_ins_m16m203" ) )
				{
					return 1.35f;
				}
				if ( IsMeleeWeaponEntity( pWep ) )
					return 0.7f;
				return 1.0f;
			}
			return 0.15f; // unarmed
		}

		return 1.0f;
	}

	bool IsAntiArmorThreat( CBaseEntity *pEnt )
	{
		if ( !pEnt || !pEnt->IsAlive() )
			return false;

		if ( FClassnameIs( pEnt, "rpg_missile" ) || FClassnameIs( pEnt, "npc_strider" ) )
			return true;

		CBaseCombatCharacter *pBCC = pEnt->MyCombatCharacterPointer();
		if ( pBCC )
		{
			CBaseCombatWeapon *pWep = pBCC->GetActiveWeapon();
			if ( pWep && (FClassnameIs( pWep, "weapon_rpg" ) || FClassnameIs( pWep, "weapon_ins_rpg7" ) ||
						  FClassnameIs( pWep, "weapon_crossbow" ) || FClassnameIs( pWep, "weapon_ins_m16m203" )) )
				return true;
		}
		return false;
	}

	// Guide an unarmed citizen away from gunfire toward a safe haven room/street
	void GuideUnarmedCitizenToHaven( CAI_BaseNPC *pSoldat, CAI_BaseNPC *pCit, const Vector &vecSafeHaven )
	{
		if ( !pSoldat || !pCit || !pCit->IsAlive() )
			return;
		if ( pCit->IsInAScript() || pCit->GetActiveWeapon() != NULL )
			return;
		CAI_FollowBehavior *pFollow = NULL;
		if ( pCit->GetBehavior( &pFollow ) && pFollow && pFollow->GetFollowTarget() != NULL )
			return; // Respect explicit player following
		if ( pCit->GetSquad() && !Q_stricmp( pCit->GetSquad()->GetName(), "player_squad" ) )
			return;

		const float flDistToHaven = (pCit->GetAbsOrigin() - vecSafeHaven).Length2D();
		if ( flDistToHaven < 110.0f )
			return;

		// Do not thrash schedules if citizen is already moving close to the same haven
		if ( pCit->IsMoving() && (pCit->GetNavigator()->GetGoalPos() - vecSafeHaven).Length2D() < 160.0f )
			return;

		pCit->m_vecLastPosition = vecSafeHaven;
		pCit->SetSchedule( SCHED_FORCED_GO_RUN );
	}
}

//-----------------------------------------------------------------------------
// Global Helpers
//-----------------------------------------------------------------------------
static const char *s_pszDoctrineNames[TACTICS_DOCTRINE_COUNT] =
{
	"none",
	"soldat",
	"rebel",
	"refugee",
	"combine_overwatch",
	"irg",
	"usmc"
};

const char *TacticsDoctrineName( TacticsDoctrine_t d )
{
	if ( d < 0 || d >= TACTICS_DOCTRINE_COUNT )
		return "none";
	return s_pszDoctrineNames[d];
}

TacticsDoctrine_t TacticsDoctrineFromString( const char *psz )
{
	if ( !psz || !psz[0] )
		return TACTICS_DOCTRINE_NONE;
	if ( !Q_stricmp( psz, "soldat" ) || !Q_stricmp( psz, "1" ) )
		return TACTICS_DOCTRINE_SOLDAT;
	if ( !Q_stricmp( psz, "rebel" ) || !Q_stricmp( psz, "resistance" ) || !Q_stricmp( psz, "2" ) )
		return TACTICS_DOCTRINE_REBEL;
	if ( !Q_stricmp( psz, "refugee" ) || !Q_stricmp( psz, "rioter" ) || !Q_stricmp( psz, "3" ) )
		return TACTICS_DOCTRINE_REFUGEE;
	if ( !Q_stricmp( psz, "combine" ) || !Q_stricmp( psz, "overwatch" ) || !Q_stricmp( psz, "combine_overwatch" ) || !Q_stricmp( psz, "4" ) )
		return TACTICS_DOCTRINE_COMBINE_OVERWATCH;
	if ( !Q_stricmp( psz, "irg" ) || !Q_stricmp( psz, "guerrilla" ) || !Q_stricmp( psz, "5" ) )
		return TACTICS_DOCTRINE_IRG;
	if ( !Q_stricmp( psz, "usmc" ) || !Q_stricmp( psz, "us" ) || !Q_stricmp( psz, "fireteam" ) || !Q_stricmp( psz, "6" ) )
		return TACTICS_DOCTRINE_USMC;
	return TACTICS_DOCTRINE_NONE;
}

bool IsTacticsDebugEnabled()
{
	return ez2_tactics_debug.GetBool() || hlz_ai_debug.GetBool();
}

int GetCitizenModelGroup( const CBaseEntity *pEntity )
{
	if ( !pEntity )
		return 1;

	const char *pszModel = STRING( pEntity->GetModelName() );
	if ( !pszModel || !pszModel[0] )
		return 1;

	const char *p = pszModel;
	while ( (p = Q_stristr( p, "group" )) != NULL )
	{
		p += 5;
		if ( *p >= '0' && *p <= '9' )
		{
			int nGroup = atoi( p );
			if ( nGroup >= 1 )
				return nGroup;
		}
	}

	if ( Q_stristr( pszModel, "rebel" ) || Q_stristr( pszModel, "resistance" ) ||
		 Q_stristr( pszModel, "brute" ) || Q_stristr( pszModel, "longfall" ) ||
		 Q_stristr( pszModel, "arctic" ) )
	{
		return 3;
	}

	return 1;
}

bool IsArmedCitizen( const CBaseEntity *pEntity )
{
	if ( !pEntity )
		return false;
	CBaseEntity *pMutable = const_cast<CBaseEntity *>(pEntity);
	if ( !pMutable->IsAlive() )
		return false;
	CAI_BaseNPC *pNPC = pMutable->MyNPCPointer();
	return (pNPC && pNPC->GetActiveWeapon() != NULL);
}

bool IsMeleeWeaponEntity( CBaseCombatWeapon *pWeapon )
{
	if ( !pWeapon )
		return false;
	if ( pWeapon->IsMeleeWeapon() )
		return true;
	if ( (pWeapon->CapabilitiesGet() & bits_CAP_WEAPON_MELEE_ATTACK1) && !(pWeapon->CapabilitiesGet() & bits_CAP_WEAPON_RANGE_ATTACK1) )
		return true;
	const char *pszClass = pWeapon->GetClassname();
	if ( pszClass && (FClassnameIs( pWeapon, "weapon_crowbar" ) || FClassnameIs( pWeapon, "weapon_stunstick" ) || Q_stristr( pszClass, "pipe" ) || Q_stristr( pszClass, "melee" )) )
		return true;
	return false;
}

TacticsDoctrine_t ResolveCitizenDoctrine( CBaseEntity *pCitizen )
{
	if ( !pCitizen || pCitizen->HasSpawnFlags( SF_NPC_USE_VANILLA_TACTICS ) )
		return TACTICS_DOCTRINE_NONE;

	CAI_BaseNPC *pNPC = pCitizen->MyNPCPointer();
	if ( !pNPC || pNPC->GetActiveWeapon() == NULL )
		return TACTICS_DOCTRINE_NONE;

	return (GetCitizenModelGroup( pCitizen ) >= 3) ? TACTICS_DOCTRINE_REBEL : TACTICS_DOCTRINE_REFUGEE;
}

bool SnapPointToNavMesh( const Vector &vecPos, Vector &outPos, float flSearchRadiusXZ, CAI_BaseNPC *pNPC )
{
	dtNavMesh *pMesh = NULL;
	dtNavMeshQuery *pQuery = NULL;
	GetNavMeshAndQuery( pNPC, pMesh, pQuery );
	if ( !pQuery )
		return false;

	float dPos[3], dNearest[3];
	SourceToDetour( vecPos, dPos );
	const float ext[3] = { flSearchRadiusXZ, 128.0f, flSearchRadiusXZ };
	dtQueryFilter filter;
	dtPolyRef polyRef = 0;

	if ( dtStatusFailed( pQuery->findNearestPoly( dPos, ext, &filter, &polyRef, dNearest ) ) || !polyRef )
		return false;

	Vector vecNav;
	DetourToSource( dNearest, vecNav );
	return SnapFloorWorld( vecNav, outPos );
}

//-----------------------------------------------------------------------------
// CEZ2_TacticsSquadCoordinator
//-----------------------------------------------------------------------------
void CEZ2_TacticsSquadCoordinator::PruneExpired()
{
	const float now = gpGlobals->curtime;

	for ( int i = (int)m_Claims.size() - 1; i >= 0; --i )
	{
		CBaseEntity *pEnt = m_Claims[i].hClaimant.Get();
		if ( !pEnt || !pEnt->IsAlive() || now >= m_Claims[i].flExpireTime )
			m_Claims.erase( m_Claims.begin() + i );
	}

	for ( int i = (int)m_EscortClaims.size() - 1; i >= 0; --i )
	{
		CBaseEntity *pSol = m_EscortClaims[i].hSoldat.Get();
		CBaseEntity *pCit = m_EscortClaims[i].hCitizen.Get();
		if ( !pSol || !pSol->IsAlive() || !pCit || !pCit->IsAlive() || IsArmedCitizen( pCit ) || now >= m_EscortClaims[i].flExpireTime )
			m_EscortClaims.erase( m_EscortClaims.begin() + i );
	}
}

void CEZ2_TacticsSquadCoordinator::ClaimPosition( CBaseEntity *pClaimant, const Vector &vecPos, TacticalPosture_t posture, float flDuration )
{
	if ( !pClaimant )
		return;
	PruneExpired();

	for ( size_t i = 0; i < m_Claims.size(); ++i )
	{
		if ( m_Claims[i].hClaimant.Get() == pClaimant )
		{
			m_Claims[i].vecPos = vecPos;
			m_Claims[i].posture = posture;
			m_Claims[i].flExpireTime = gpGlobals->curtime + flDuration;
			return;
		}
	}

	TacticalClaim_t c;
	c.hClaimant = pClaimant;
	c.vecPos = vecPos;
	c.posture = posture;
	c.flExpireTime = gpGlobals->curtime + flDuration;
	m_Claims.push_back( c );
}

void CEZ2_TacticsSquadCoordinator::ReleaseClaim( CBaseEntity *pClaimant )
{
	if ( !pClaimant )
		return;
	for ( int i = (int)m_Claims.size() - 1; i >= 0; --i )
	{
		if ( m_Claims[i].hClaimant.Get() == pClaimant )
			m_Claims.erase( m_Claims.begin() + i );
	}
}

bool CEZ2_TacticsSquadCoordinator::IsPositionClaimedByOther( CBaseEntity *pClaimant, const Vector &vecPos, float flMinSpacing )
{
	PruneExpired();
	const float flMinSqr = flMinSpacing * flMinSpacing;

	for ( size_t i = 0; i < m_Claims.size(); ++i )
	{
		CBaseEntity *pOther = m_Claims[i].hClaimant.Get();
		if ( !pOther || pOther == pClaimant )
			continue;
		if ( m_Claims[i].vecPos.DistToSqr( vecPos ) < flMinSqr )
			return true;
	}
	return false;
}

void CEZ2_TacticsSquadCoordinator::CountSquadPostures( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outFlankers, int &outSuppressors )
{
	outFlankers = 0;
	outSuppressors = 0;
	if ( !pSquad )
		return;
	PruneExpired();

	for ( size_t i = 0; i < m_Claims.size(); ++i )
	{
		CBaseEntity *pEnt = m_Claims[i].hClaimant.Get();
		if ( !pEnt || pEnt == pExclude )
			continue;
		CAI_BaseNPC *pNPC = pEnt->MyNPCPointer();
		if ( !pNPC || pNPC->GetSquad() != pSquad )
			continue;

		if ( m_Claims[i].posture == TACTIC_FLANK || m_Claims[i].posture == TACTIC_OVERWATCH_PIN )
			outFlankers++;
		else if ( m_Claims[i].posture == TACTIC_FIX_BY_FIRE || m_Claims[i].posture == TACTIC_OVERWATCH_SUPPRESS )
			outSuppressors++;
	}
}

void CEZ2_TacticsSquadCoordinator::RegisterController( CAI_TacticsController *pCtrl )
{
	if ( !pCtrl )
		return;
	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		if ( m_Controllers[i] == pCtrl )
			return;
	}
	m_Controllers.push_back( pCtrl );
}

void CEZ2_TacticsSquadCoordinator::UnregisterController( CAI_TacticsController *pCtrl )
{
	for ( int i = (int)m_Controllers.size() - 1; i >= 0; --i )
	{
		if ( m_Controllers[i] == pCtrl )
			m_Controllers.erase( m_Controllers.begin() + i );
	}
}

CombineSquadNetwork_t *CEZ2_TacticsSquadCoordinator::GetCombineNetwork( CAI_Squad *pSquad, bool bCreate )
{
	if ( !pSquad )
		return NULL;
	for ( size_t i = 0; i < m_CombineNetworks.size(); ++i )
	{
		if ( m_CombineNetworks[i].pSquad == pSquad )
			return &m_CombineNetworks[i];
	}
	if ( !bCreate )
		return NULL;

	CombineSquadNetwork_t net;
	net.pSquad = pSquad;
	m_CombineNetworks.push_back( net );
	return &m_CombineNetworks.back();
}

void CEZ2_TacticsSquadCoordinator::RemoveCombineNetwork( CAI_Squad *pSquad )
{
	for ( int i = (int)m_CombineNetworks.size() - 1; i >= 0; --i )
	{
		if ( m_CombineNetworks[i].pSquad == pSquad )
			m_CombineNetworks.erase( m_CombineNetworks.begin() + i );
	}
}

void CEZ2_TacticsSquadCoordinator::UpdateCombineTelemetry( CAI_Squad *pSquad, CBaseEntity *pEnemy, const Vector &vecPos, bool bVisual )
{
	if ( !pSquad || !pEnemy || !pEnemy->IsAlive() )
		return;

	CombineSquadNetwork_t *pNet = GetCombineNetwork( pSquad, true );
	const float now = gpGlobals->curtime;

	if ( bVisual || pNet->hPrimaryEnemy.Get() != pEnemy || (now - pNet->flLastVisualTime) > 0.35f )
	{
		Vector vecVel = pEnemy->GetAbsVelocity();
		if ( vecVel.Length2DSqr() < 4.0f && pNet->hPrimaryEnemy.Get() == pEnemy )
		{
			float dt = MAX( 0.05f, now - pNet->flLastVisualTime );
			if ( dt < 1.5f )
				vecVel = (vecPos - pNet->vecSharedTargetPos) / dt;
		}
		pNet->hPrimaryEnemy = pEnemy;
		pNet->vecSharedTargetPos = vecPos;
		pNet->vecSharedTargetVel = vecVel;
		if ( bVisual )
		{
			pNet->flLastVisualTime = now;
			pNet->flTargetCoverDuration = 0.0f;
			pNet->bAnyVisual = true;
		}
	}
}

void CEZ2_TacticsSquadCoordinator::TickCombineSquadNetwork( CAI_Squad *pSquad )
{
	if ( !pSquad )
		return;

	CombineSquadNetwork_t *pNet = GetCombineNetwork( pSquad, true );
	const float now = gpGlobals->curtime;
	if ( now < pNet->flNextTelemetryTick )
		return;

	const float dt = (pNet->flNextTelemetryTick > 0.0f) ? clamp( now - (pNet->flNextTelemetryTick - 0.2f), 0.05f, 1.0f ) : 0.2f;
	pNet->flNextTelemetryTick = now + 0.2f;

	if ( now >= pNet->flNextBoundSwitchTime )
	{
		pNet->iBoundElement = 1 - pNet->iBoundElement;
		pNet->flNextBoundSwitchTime = now + 3.5f;
	}

	bool bAnySeeing = false;
	CBaseEntity *pSharedEnemy = pNet->hPrimaryEnemy.Get();
	AISquadIter_t iter;
	int nAlive = 0;

	for ( CAI_BaseNPC *pM = pSquad->GetFirstMember( &iter ); pM; pM = pSquad->GetNextMember( &iter ) )
	{
		if ( !pM->IsAlive() )
			continue;
		nAlive++;

		if ( pM->HasCondition( COND_SEE_ENEMY ) && pM->GetEnemy() )
		{
			bAnySeeing = true;
			pSharedEnemy = pM->GetEnemy();
			pNet->hPrimaryEnemy = pSharedEnemy;
			pNet->vecSharedTargetPos = pSharedEnemy->GetAbsOrigin();
			pNet->vecSharedTargetVel = pSharedEnemy->GetAbsVelocity();
			pNet->flLastVisualTime = now;
		}
	}

	if ( nAlive == 0 )
	{
		RemoveCombineNetwork( pSquad );
		return;
	}

	pNet->bAnyVisual = bAnySeeing;
	if ( bAnySeeing )
		pNet->flTargetCoverDuration = 0.0f;
	else if ( pSharedEnemy && pSharedEnemy->IsAlive() )
		pNet->flTargetCoverDuration += dt;
	else
		pNet->flTargetCoverDuration = 0.0f;

	// Assign Flush + Left/Right Pin units when enemy has been entrenched > 2.5s
	if ( pNet->flTargetCoverDuration > 2.5f && pSharedEnemy && pSharedEnemy->IsAlive() )
	{
		CBaseEntity *pCurFlush = pNet->hFlushUnit.Get();
		CBaseEntity *pCurLeft = pNet->hPinLeftUnit.Get();
		CBaseEntity *pCurRight = pNet->hPinRightUnit.Get();

		if ( !pCurFlush || !pCurFlush->IsAlive() )
			pNet->hFlushUnit = NULL;
		if ( !pCurLeft || !pCurLeft->IsAlive() )
			pNet->hPinLeftUnit = NULL;
		if ( !pCurRight || !pCurRight->IsAlive() )
			pNet->hPinRightUnit = NULL;

		for ( CAI_BaseNPC *pM = pSquad->GetFirstMember( &iter ); pM; pM = pSquad->GetNextMember( &iter ) )
		{
			if ( !pM->IsAlive() )
				continue;
			if ( !pNet->hFlushUnit.Get() && (pM->HasCondition( COND_CAN_RANGE_ATTACK2 ) || pM->CapabilitiesGet() & bits_CAP_INNATE_RANGE_ATTACK2) )
			{
				pNet->hFlushUnit = pM;
				continue;
			}
			if ( pM == pNet->hFlushUnit.Get() )
				continue;
			if ( !pNet->hPinLeftUnit.Get() && pM != pNet->hPinRightUnit.Get() )
			{
				pNet->hPinLeftUnit = pM;
				continue;
			}
			if ( !pNet->hPinRightUnit.Get() && pM != pNet->hPinLeftUnit.Get() )
			{
				pNet->hPinRightUnit = pM;
				continue;
			}
		}
	}
	else
	{
		pNet->hFlushUnit = NULL;
		pNet->hPinLeftUnit = NULL;
		pNet->hPinRightUnit = NULL;
	}
}

void CEZ2_TacticsSquadCoordinator::CountRebelSquadSlots( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outFixers, int &outFlankers )
{
	outFixers = 0;
	outFlankers = 0;
	if ( !pSquad )
		return;
	PruneExpired();

	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( !pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive() || pC->m_pOwner == pExclude )
			continue;
		if ( pC->m_pOwner->GetSquad() != pSquad || pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_REBEL )
			continue;

		if ( pC->m_ActivePosture == TACTIC_FIX_BY_FIRE )
			outFixers++;
		else if ( pC->m_ActivePosture == TACTIC_FLANK )
			outFlankers++;
	}
}

bool CEZ2_TacticsSquadCoordinator::CanClaimRebelFixerSlot( CAI_Squad *pSquad, CAI_BaseNPC *pExclude )
{
	int nFixers = 0, nFlankers = 0;
	CountRebelSquadSlots( pSquad, pExclude, nFixers, nFlankers );
	return (nFixers < 2);
}

void CEZ2_TacticsSquadCoordinator::CountIrgSquadSlots( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outDiversions, int &outFlankers )
{
	outDiversions = 0;
	outFlankers = 0;
	if ( !pSquad )
		return;
	PruneExpired();

	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( !pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive() || pC->m_pOwner == pExclude )
			continue;
		if ( pC->m_pOwner->GetSquad() != pSquad || pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_IRG )
			continue;

		if ( pC->m_bIrgIsDiversion || pC->m_ActivePosture == TACTIC_IRG_DIVERSION )
			outDiversions++;
		else if ( pC->m_ActivePosture == TACTIC_IRG_FLANK )
			outFlankers++;
	}
}

bool CEZ2_TacticsSquadCoordinator::ShouldIrgBeDiversion( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outDiversions, int &outFlankers )
{
	CountIrgSquadSlots( pSquad, pExclude, outDiversions, outFlankers );
	if ( !pSquad )
		return true;

	int nAliveIrg = 0;
	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( pC && pC->m_pOwner && pC->m_pOwner->IsAlive() && pC->m_pOwner->GetSquad() == pSquad && pC->GetEffectiveDoctrine() == TACTICS_DOCTRINE_IRG )
			nAliveIrg++;
	}

	const int nMaxDiversions = (nAliveIrg >= 4) ? 2 : 1;
	return (outDiversions < nMaxDiversions);
}

bool CEZ2_TacticsSquadCoordinator::HasIrgActiveFlankerInPosition( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, CBaseEntity *pEnemy )
{
	if ( !pSquad || !pEnemy )
		return false;

	const Vector vecEnemyFwd = GetEnemyForwardFlat( pEnemy );
	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( !pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive() || pC->m_pOwner == pExclude )
			continue;
		if ( pC->m_pOwner->GetSquad() != pSquad || pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_IRG )
			continue;

		if ( pC->m_ActivePosture == TACTIC_IRG_FLANK && !pC->m_bMovingToGoal )
		{
			Vector vecFromEnemy = pC->m_pOwner->GetAbsOrigin() - pEnemy->GetAbsOrigin();
			vecFromEnemy.z = 0.0f;
			if ( VectorNormalize( vecFromEnemy ) > 0.1f && vecFromEnemy.Dot( vecEnemyFwd ) < 0.45f )
				return true;
		}
	}
	return false;
}

void CEZ2_TacticsSquadCoordinator::CountUsmcSquadSlots( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, int &outBaseOfFire, int &outBounders )
{
	outBaseOfFire = 0;
	outBounders = 0;
	if ( !pSquad )
		return;
	PruneExpired();

	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( !pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive() || pC->m_pOwner == pExclude )
			continue;
		if ( pC->m_pOwner->GetSquad() != pSquad || pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_USMC )
			continue;

		if ( pC->m_bUsmcIsBaseOfFire || pC->m_ActivePosture == TACTIC_USMC_BASE_OF_FIRE )
			outBaseOfFire++;
		else if ( pC->m_ActivePosture == TACTIC_USMC_BOUND || pC->m_ActivePosture == TACTIC_USMC_FLANK )
			outBounders++;
	}
}

bool CEZ2_TacticsSquadCoordinator::ShouldUsmcBeBaseOfFire( CAI_Squad *pSquad, CAI_BaseNPC *pExclude, TacticalRole_t selfRole, int &outBaseOfFire, int &outBounders )
{
	CountUsmcSquadSlots( pSquad, pExclude, outBaseOfFire, outBounders );
	if ( !pSquad )
		return (selfRole == TACTICAL_ROLE_SUPPORT || selfRole == TACTICAL_ROLE_OVERWATCH);

	// Support / Overwatch gunners always anchor Base-of-Fire
	if ( selfRole == TACTICAL_ROLE_SUPPORT || selfRole == TACTICAL_ROLE_OVERWATCH )
		return true;

	// Breachers prioritize bounding & flanking unless zero fire support exists in squad
	int nAliveUsmc = 0;
	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( pC && pC->m_pOwner && pC->m_pOwner->IsAlive() && pC->m_pOwner->GetSquad() == pSquad && pC->GetEffectiveDoctrine() == TACTICS_DOCTRINE_USMC )
			nAliveUsmc++;
	}

	if ( selfRole == TACTICAL_ROLE_BREACHER && nAliveUsmc >= 2 && outBaseOfFire >= 1 )
		return false;

	const int nDesiredAnchors = (nAliveUsmc >= 4) ? 2 : 1;
	return (outBaseOfFire < nDesiredAnchors);
}

bool CEZ2_TacticsSquadCoordinator::HasUsmcBaseOfFireActive( CAI_Squad *pSquad, CAI_BaseNPC *pExclude )
{
	if ( !pSquad )
		return false;

	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( !pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive() || pC->m_pOwner == pExclude )
			continue;
		if ( pC->m_pOwner->GetSquad() != pSquad || pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_USMC )
			continue;

		if ( (pC->m_bUsmcIsBaseOfFire || pC->m_ActivePosture == TACTIC_USMC_BASE_OF_FIRE) &&
			 !pC->m_bMovingToGoal &&
			 pC->m_pOwner->HasCondition( COND_SEE_ENEMY ) )
		{
			return true;
		}
	}
	return false;
}

CAI_TacticsController *CEZ2_TacticsSquadCoordinator::FindBuddySoldat( CAI_TacticsController *pSelf, float flMaxDist )
{
	if ( !pSelf || !pSelf->m_pOwner )
		return NULL;

	const Vector vecMe = pSelf->m_pOwner->GetAbsOrigin();
	const float flMaxSqr = flMaxDist * flMaxDist;
	CAI_TacticsController *pBest = NULL;
	float flBestDistSqr = flMaxSqr;

	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pOther = m_Controllers[i];
		if ( !pOther || pOther == pSelf || !pOther->m_pOwner || !pOther->m_pOwner->IsAlive() )
			continue;
		if ( pOther->GetEffectiveDoctrine() != TACTICS_DOCTRINE_SOLDAT )
			continue;

		// Same squad OR friendly Soldats operating closely together
		if ( pSelf->m_pOwner->GetSquad() && pOther->m_pOwner->GetSquad() && pSelf->m_pOwner->GetSquad() != pOther->m_pOwner->GetSquad() )
			continue;

		float d2 = vecMe.DistToSqr( pOther->m_pOwner->GetAbsOrigin() );
		if ( d2 < flBestDistSqr )
		{
			flBestDistSqr = d2;
			pBest = pOther;
		}
	}
	return pBest;
}

bool CEZ2_TacticsSquadCoordinator::EvaluateSoldatThreatBalance( CAI_TacticsController *pSelf, float &outThreatRatio, int &outPeakCount, int &outAliveCount )
{
	outThreatRatio = 1.0f;
	outAliveCount = 1;
	outPeakCount = 1;
	if ( !pSelf || !pSelf->m_pOwner )
		return false;

	CAI_BaseNPC *pOwner = pSelf->m_pOwner;
	const Vector vecCenter = pOwner->GetAbsOrigin();
	const float flRadiusSqr = 1000.0f * 1000.0f;

	float flFriendlyStrength = 0.0f;
	float flEnemyThreat = 0.0f;
	int nAliveSoldats = 0;

	// Friendly Soldats & nearby friendly npc_t72
	for ( size_t i = 0; i < m_Controllers.size(); ++i )
	{
		CAI_TacticsController *pC = m_Controllers[i];
		if ( !pC || !pC->m_pOwner || !pC->m_pOwner->IsAlive() )
			continue;
		if ( pC->GetEffectiveDoctrine() != TACTICS_DOCTRINE_SOLDAT )
			continue;
		if ( vecCenter.DistToSqr( pC->m_pOwner->GetAbsOrigin() ) > flRadiusSqr )
			continue;

		nAliveSoldats++;
		float hpPct = (float)pC->m_pOwner->GetHealth() / (float)MAX( 1, pC->m_pOwner->GetMaxHealth() );
		flFriendlyStrength += 0.5f + 0.5f * clamp( hpPct, 0.1f, 1.0f );
	}

	CBaseEntity *pTank = NULL;
	while ( (pTank = gEntList.FindEntityByClassname( pTank, "npc_t72" )) != NULL )
	{
		if ( pTank->IsAlive() && pOwner->IRelationType( pTank ) != D_HT && vecCenter.DistToSqr( pTank->GetAbsOrigin() ) <= 1200.0f * 1200.0f )
			flFriendlyStrength += 3.0f;
	}

	// Hostile entities known or nearby within 1000u
	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
		if ( !pAI || !pAI->IsAlive() || pAI == pOwner )
			continue;
		if ( vecCenter.DistToSqr( pAI->GetAbsOrigin() ) > flRadiusSqr )
			continue;
		if ( pOwner->IRelationType( pAI ) == D_HT )
			flEnemyThreat += ThreatWeightForEntity( pAI );
	}

	CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
	if ( pPlayer && pPlayer->IsAlive() && pOwner->IRelationType( pPlayer ) == D_HT && vecCenter.DistToSqr( pPlayer->GetAbsOrigin() ) <= flRadiusSqr )
		flEnemyThreat += ThreatWeightForEntity( pPlayer );

	pSelf->m_iPeakSquadStrength = MAX( pSelf->m_iPeakSquadStrength, nAliveSoldats );
	outAliveCount = nAliveSoldats;
	outPeakCount = pSelf->m_iPeakSquadStrength;
	outThreatRatio = flEnemyThreat / MAX( 0.5f, flFriendlyStrength );
	return true;
}

bool CEZ2_TacticsSquadCoordinator::IsUnarmedCitizenAlreadyEscorted( CBaseEntity *pCitizen, CBaseEntity *pIgnoreSoldat, float flClusterRadius )
{
	if ( !pCitizen )
		return false;
	PruneExpired();

	const float flClusterSqr = flClusterRadius * flClusterRadius;
	for ( size_t i = 0; i < m_EscortClaims.size(); ++i )
	{
		CBaseEntity *pSol = m_EscortClaims[i].hSoldat.Get();
		CBaseEntity *pClaimedCit = m_EscortClaims[i].hCitizen.Get();
		if ( !pSol || !pSol->IsAlive() || !pClaimedCit || !pClaimedCit->IsAlive() )
			continue;
		if ( pSol == pIgnoreSoldat )
			continue;
		if ( pClaimedCit == pCitizen || pClaimedCit->GetAbsOrigin().DistToSqr( pCitizen->GetAbsOrigin() ) <= flClusterSqr )
			return true;
	}
	return false;
}

bool CEZ2_TacticsSquadCoordinator::TryClaimCivilianEscort( CAI_BaseNPC *pSoldat, CBaseEntity *pUnarmedCit, const Vector &vecSafeHaven )
{
	if ( !pSoldat || !pUnarmedCit || IsArmedCitizen( pUnarmedCit ) )
		return false;
	PruneExpired();

	if ( IsUnarmedCitizenAlreadyEscorted( pUnarmedCit, pSoldat, 220.0f ) )
		return false;

	for ( size_t i = 0; i < m_EscortClaims.size(); ++i )
	{
		if ( m_EscortClaims[i].hSoldat.Get() == pSoldat )
		{
			m_EscortClaims[i].hCitizen = pUnarmedCit;
			m_EscortClaims[i].vecSafeHaven = vecSafeHaven;
			m_EscortClaims[i].flExpireTime = gpGlobals->curtime + 12.0f;
			return true;
		}
	}

	CivilianEscortClaim_t ec;
	ec.hSoldat = pSoldat;
	ec.hCitizen = pUnarmedCit;
	ec.vecSafeHaven = vecSafeHaven;
	ec.flExpireTime = gpGlobals->curtime + 12.0f;
	m_EscortClaims.push_back( ec );
	return true;
}

void CEZ2_TacticsSquadCoordinator::ReleaseCivilianEscort( CBaseEntity *pSoldat )
{
	if ( !pSoldat )
		return;
	for ( int i = (int)m_EscortClaims.size() - 1; i >= 0; --i )
	{
		if ( m_EscortClaims[i].hSoldat.Get() == pSoldat )
			m_EscortClaims.erase( m_EscortClaims.begin() + i );
	}
}

void CEZ2_TacticsSquadCoordinator::ReleaseEscortForCitizen( CBaseEntity *pCitizen )
{
	if ( !pCitizen )
		return;
	for ( int i = (int)m_EscortClaims.size() - 1; i >= 0; --i )
	{
		if ( m_EscortClaims[i].hCitizen.Get() == pCitizen )
			m_EscortClaims.erase( m_EscortClaims.begin() + i );
	}
}

bool CEZ2_TacticsSquadCoordinator::GetEscortAssignment( CBaseEntity *pSoldat, CBaseEntity **ppOutCitizen, Vector *pOutHaven )
{
	PruneExpired();
	for ( size_t i = 0; i < m_EscortClaims.size(); ++i )
	{
		if ( m_EscortClaims[i].hSoldat.Get() == pSoldat )
		{
			if ( ppOutCitizen )
				*ppOutCitizen = m_EscortClaims[i].hCitizen.Get();
			if ( pOutHaven )
				*pOutHaven = m_EscortClaims[i].vecSafeHaven;
			return (m_EscortClaims[i].hCitizen.Get() != NULL);
		}
	}
	return false;
}

//-----------------------------------------------------------------------------
// CAI_TacticsController
//-----------------------------------------------------------------------------
CAI_TacticsController::CAI_TacticsController()
	: m_pOwner( NULL )
	, m_Role( TACTICAL_ROLE_ASSAULT )
	, m_iSoldatRole( 0 )
	, m_Doctrine( TACTICS_DOCTRINE_NONE )
	, m_ActivePosture( TACTIC_NONE )
	, m_vecTacticalGoal( vec3_origin )
	, m_vecFaceTarget( vec3_origin )
	, m_vecLastPeekPos( vec3_origin )
	, m_vecLastEnemyLKP( vec3_origin )
	, m_eMoveActivity( ACT_RUN )
	, m_flArrivalTolerance( 48.0f )
	, m_bMovingToGoal( false )
	, m_bCrouchOnArrival( false )
	, m_bAtGoal( false )
	, m_flNextEvalTime( 0.0f )
	, m_flPostureHoldUntil( 0.0f )
	, m_flGoalStartedTime( 0.0f )
	, m_flLastThinkTime( 0.0f )
	, m_flLastSeenEnemyTime( 0.0f )
	, m_flCoverEnterTime( 0.0f )
	, m_flPeekStartTime( 0.0f )
	, m_flRecentDamage( 0.0f )
	, m_iLastHealth( 0 )
	, m_iPeakSquadStrength( 1 )
	, m_flSuppression( 0.0f )
	, m_flConcealUntil( 0.0f )
	, m_flLKPWatchUntil( 0.0f )
	, m_flNextReactionFireAt( 0.0f )
	, m_flNextThreatBalanceCheck( 0.0f )
	, m_flFallbackActiveUntil( 0.0f )
	, m_iConsecutivePeeksSameSpot( 0 )
	, m_bWasSeeingEnemy( false )
	, m_bArmorSupportActive( false )
	, m_flLastTankHealthPct( 1.0f )
	, m_bHighLowKneeling( false )
	, m_bHighLowJustReleased( false )
	, m_flHighLowHoldUntil( 0.0f )
	, m_flSoldatDuckUntil( 0.0f )
	, m_flBaseMorale( 65.0f )
	, m_flEffectiveMorale( 65.0f )
	, m_flStartleUntil( 0.0f )
	, m_flFixationUntil( 0.0f )
	, m_flRoutUntil( 0.0f )
	, m_bFirstContactTriggered( false )
	, m_iLastBurstSize( 3 )
	, m_iOverwatchSlot( 0 )
	, m_flNextAltFireCheck( 0.0f )
	, m_bIrgAmbushReady( true )
	, m_bIrgIsDiversion( false )
	, m_flIrgAmbushStartedAt( 0.0f )
	, m_flIrgNextShiftAt( 0.0f )
	, m_flIrgLastFlankSide( 1.0f )
	, m_flIrgSurpriseBonusUntil( 0.0f )
	, m_iIrgBurstsFromAngle( 0 )
	, m_bUsmcIsBaseOfFire( false )
	, m_flUsmcNextBoundAt( 0.0f )
	, m_flUsmcNextGrenadeCheckAt( 0.0f )
	, m_flUsmcLastFlankSide( 1.0f )
	, m_iUsmcBurstsFromPos( 0 )
{
}

CAI_TacticsController::~CAI_TacticsController()
{
	ReleaseActiveClaims();
	g_EZ2TacticsCoordinator.UnregisterController( this );
}

void CAI_TacticsController::Init( CAI_BaseNPC *pOwner, TacticalRole_t role, TacticsDoctrine_t doctrine )
{
	m_pOwner = pOwner;
	m_Role = role;
	m_Doctrine = doctrine;
	m_ActivePosture = TACTIC_NONE;
	m_bMovingToGoal = false;
	m_bCrouchOnArrival = false;
	m_bAtGoal = false;
	m_eMoveActivity = ACT_RUN;
	m_flArrivalTolerance = 48.0f;
	m_flNextEvalTime = gpGlobals->curtime + RandomFloat( 0.15f, 0.45f );
	m_flPostureHoldUntil = 0.0f;
	m_flGoalStartedTime = 0.0f;
	m_flLastThinkTime = gpGlobals->curtime;
	m_flLastSeenEnemyTime = 0.0f;
	m_flCoverEnterTime = gpGlobals->curtime;
	m_flPeekStartTime = 0.0f;
	m_flRecentDamage = 0.0f;
	m_iLastHealth = pOwner ? pOwner->GetHealth() : 0;
	m_iPeakSquadStrength = 1;

	m_flSuppression = 0.0f;
	m_flConcealUntil = 0.0f;
	m_flLKPWatchUntil = 0.0f;
	m_flNextReactionFireAt = 0.0f;
	m_flNextThreatBalanceCheck = 0.0f;
	m_flFallbackActiveUntil = 0.0f;
	m_iConsecutivePeeksSameSpot = 0;
	m_bWasSeeingEnemy = false;
	m_bArmorSupportActive = false;
	m_flLastTankHealthPct = 1.0f;
	m_hSupportTank = NULL;
	m_bHighLowKneeling = false;
	m_bHighLowJustReleased = false;
	m_flHighLowHoldUntil = 0.0f;
	m_flSoldatDuckUntil = 0.0f;

	m_flBaseMorale = 65.0f;
	m_flEffectiveMorale = 65.0f;
	m_flStartleUntil = 0.0f;
	m_flFixationUntil = 0.0f;
	m_flRoutUntil = 0.0f;
	m_hFixatedEnemy = NULL;
	m_bFirstContactTriggered = false;
	m_iLastBurstSize = 3;
	m_iOverwatchSlot = pOwner ? (pOwner->entindex() & 1) : 0;
	m_flNextAltFireCheck = 0.0f;

	m_bIrgAmbushReady = true;
	m_bIrgIsDiversion = false;
	m_flIrgAmbushStartedAt = 0.0f;
	m_flIrgNextShiftAt = 0.0f;
	m_flIrgLastFlankSide = (pOwner && (pOwner->entindex() & 1)) ? 1.0f : -1.0f;
	m_flIrgSurpriseBonusUntil = 0.0f;
	m_iIrgBurstsFromAngle = 0;

	m_bUsmcIsBaseOfFire = (role == TACTICAL_ROLE_SUPPORT || role == TACTICAL_ROLE_OVERWATCH);
	m_flUsmcNextBoundAt = 0.0f;
	m_flUsmcNextGrenadeCheckAt = 0.0f;
	m_flUsmcLastFlankSide = (pOwner && (pOwner->entindex() & 1)) ? -1.0f : 1.0f;
	m_iUsmcBurstsFromPos = 0;

	g_EZ2TacticsCoordinator.RegisterController( this );
}

TacticsDoctrine_t CAI_TacticsController::GetEffectiveDoctrine() const
{
	if ( !ez2_tactics_enable.GetBool() || !m_pOwner || m_pOwner->HasSpawnFlags( SF_NPC_USE_VANILLA_TACTICS ) )
		return TACTICS_DOCTRINE_NONE;

	const int iOverride = ez2_tactics_doctrine_override.GetInt();
	if ( iOverride >= 0 && iOverride < TACTICS_DOCTRINE_COUNT )
	{
		// Still respect unarmed citizen gate even when override is active
		if ( m_Doctrine == TACTICS_DOCTRINE_NONE && m_pOwner->GetActiveWeapon() == NULL )
			return TACTICS_DOCTRINE_NONE;
		return (TacticsDoctrine_t)iOverride;
	}

	return m_Doctrine;
}

bool CAI_TacticsController::UsesCustomDoctrine() const
{
	return (GetEffectiveDoctrine() != TACTICS_DOCTRINE_NONE);
}

void CAI_TacticsController::ReleaseActiveClaims()
{
	if ( m_pOwner )
	{
		g_EZ2TacticsCoordinator.ReleaseClaim( m_pOwner );
		g_EZ2TacticsCoordinator.ReleaseCivilianEscort( m_pOwner );
	}
}

void CAI_TacticsController::OnKilled()
{
	ReleaseActiveClaims();
	m_bMovingToGoal = false;
	m_ActivePosture = TACTIC_NONE;
	m_bArmorSupportActive = false;
}

void CAI_TacticsController::OnEnemyTelemetry( CBaseEntity *pEnemy, const Vector &vecPos )
{
	if ( !m_pOwner || !pEnemy || !UsesCustomDoctrine() )
		return;

	if ( GetEffectiveDoctrine() == TACTICS_DOCTRINE_COMBINE_OVERWATCH && m_pOwner->GetSquad() )
	{
		const bool bVisual = m_pOwner->HasCondition( COND_SEE_ENEMY ) && (m_pOwner->GetEnemy() == pEnemy);
		g_EZ2TacticsCoordinator.UpdateCombineTelemetry( m_pOwner->GetSquad(), pEnemy, vecPos, bVisual );
	}
}

void CAI_TacticsController::OnTakeDamage( const CTakeDamageInfo &info )
{
	if ( !m_pOwner || !UsesCustomDoctrine() )
		return;

	const float flDmg = info.GetDamage();
	m_flRecentDamage += flDmg;

	const TacticsDoctrine_t doc = GetEffectiveDoctrine();
	if ( doc == TACTICS_DOCTRINE_SOLDAT )
	{
		float flMult = (m_bArmorSupportActive && m_flLastTankHealthPct >= 0.30f) ? 0.5f : 1.0f;
		float flAdd = (info.GetDamageType() & DMG_BLAST) ? 60.0f : 45.0f;
		m_flSuppression = MIN( 100.0f, m_flSuppression + flAdd * flMult );
		if ( m_flSuppression >= 65.0f )
			m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.5f, 2.5f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_IRG )
	{
		float flAdd = (info.GetDamageType() & DMG_BLAST) ? 55.0f : 40.0f;
		m_flSuppression = MIN( 100.0f, m_flSuppression + flAdd );
		m_bIrgAmbushReady = false;
		if ( m_flSuppression >= 45.0f )
			m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.0f, 1.8f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_USMC )
	{
		float flMult = (m_Role == TACTICAL_ROLE_SUPPORT) ? 0.75f : 1.0f;
		float flAdd = (info.GetDamageType() & DMG_BLAST) ? 55.0f : 38.0f;
		m_flSuppression = MIN( 100.0f, m_flSuppression + flAdd * flMult );
		if ( m_flSuppression >= 65.0f )
			m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.2f, 2.0f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_REFUGEE )
	{
		float flPenalty = (info.GetDamageType() & DMG_BLAST) ? 30.0f : 25.0f;
		m_flBaseMorale = MAX( 0.0f, m_flBaseMorale - flPenalty );
	}
}

void CAI_TacticsController::OnBulletWhiz( const Vector &vecSoundOrigin )
{
	if ( !m_pOwner || !UsesCustomDoctrine() )
		return;
	if ( m_pOwner->GetAbsOrigin().DistToSqr( vecSoundOrigin ) > 250.0f * 250.0f )
		return;

	const TacticsDoctrine_t doc = GetEffectiveDoctrine();
	if ( doc == TACTICS_DOCTRINE_SOLDAT )
	{
		float flMult = (m_bArmorSupportActive && m_flLastTankHealthPct >= 0.30f) ? 0.5f : 1.0f;
		m_flSuppression = MIN( 100.0f, m_flSuppression + 25.0f * flMult );
		if ( m_flSuppression >= 65.0f )
			m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.5f, 2.5f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_IRG )
	{
		m_flSuppression = MIN( 100.0f, m_flSuppression + 22.0f );
		if ( m_flSuppression >= 45.0f )
			m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.0f, 1.8f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_USMC )
	{
		float flMult = (m_Role == TACTICAL_ROLE_SUPPORT) ? 0.75f : 1.0f;
		m_flSuppression = MIN( 100.0f, m_flSuppression + 20.0f * flMult );
		if ( m_flSuppression >= 65.0f )
			m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.2f, 2.0f ) );
	}
}

void CAI_TacticsController::OnDangerSound( const Vector &vecSoundOrigin )
{
	if ( !m_pOwner || !UsesCustomDoctrine() )
		return;
	if ( m_pOwner->GetAbsOrigin().DistToSqr( vecSoundOrigin ) > 380.0f * 380.0f )
		return;

	const TacticsDoctrine_t doc = GetEffectiveDoctrine();
	if ( doc == TACTICS_DOCTRINE_SOLDAT )
	{
		float flMult = (m_bArmorSupportActive && m_flLastTankHealthPct >= 0.30f) ? 0.5f : 1.0f;
		m_flSuppression = MIN( 100.0f, m_flSuppression + 60.0f * flMult );
		m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.8f, 2.5f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_IRG )
	{
		m_flSuppression = MIN( 100.0f, m_flSuppression + 55.0f );
		m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.4f, 2.0f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_USMC )
	{
		m_flSuppression = MIN( 100.0f, m_flSuppression + 50.0f );
		m_flConcealUntil = MAX( m_flConcealUntil, gpGlobals->curtime + RandomFloat( 1.4f, 2.2f ) );
	}
	else if ( doc == TACTICS_DOCTRINE_REFUGEE )
	{
		m_flBaseMorale = MAX( 0.0f, m_flBaseMorale - 30.0f );
	}
}

void CAI_TacticsController::OnFriendlyKilled( CBaseEntity *pFriend )
{
	if ( !m_pOwner || !pFriend || !UsesCustomDoctrine() )
		return;

	if ( GetEffectiveDoctrine() == TACTICS_DOCTRINE_REFUGEE )
	{
		if ( m_pOwner->GetAbsOrigin().DistToSqr( pFriend->GetAbsOrigin() ) <= 500.0f * 500.0f )
			m_flBaseMorale = MAX( 0.0f, m_flBaseMorale - 35.0f );
	}
}

void CAI_TacticsController::OnWeaponChanged( CBaseCombatWeapon *pNewWeapon )
{
	if ( !m_pOwner )
		return;

	if ( !pNewWeapon )
	{
		// Unarmed citizen loses custom combat doctrine immediately
		if ( m_Doctrine == TACTICS_DOCTRINE_REBEL || m_Doctrine == TACTICS_DOCTRINE_REFUGEE )
		{
			SetDoctrine( TACTICS_DOCTRINE_NONE );
			ReleaseActiveClaims();
			m_bMovingToGoal = false;
			m_ActivePosture = TACTIC_NONE;
		}
		return;
	}

	// If this NPC is a Citizen acquiring a weapon dynamically, promote from NONE to Rebel/Refugee
	if ( FClassnameIs( m_pOwner, "npc_citizen" ) && !m_pOwner->HasSpawnFlags( SF_NPC_USE_VANILLA_TACTICS ) )
	{
		TacticsDoctrine_t nextDoc = (GetCitizenModelGroup( m_pOwner ) >= 3) ? TACTICS_DOCTRINE_REBEL : TACTICS_DOCTRINE_REFUGEE;
		SetDoctrine( nextDoc );
		g_EZ2TacticsCoordinator.ReleaseEscortForCitizen( m_pOwner );
	}
}

void CAI_TacticsController::OnFiredBurst()
{
	if ( !m_pOwner )
		return;

	const TacticsDoctrine_t doc = GetEffectiveDoctrine();
	if ( doc == TACTICS_DOCTRINE_SOLDAT )
	{
		if ( m_vecLastPeekPos.DistToSqr( m_pOwner->GetAbsOrigin() ) <= 64.0f * 64.0f )
			m_iConsecutivePeeksSameSpot++;
		else
		{
			m_vecLastPeekPos = m_pOwner->GetAbsOrigin();
			m_iConsecutivePeeksSameSpot = 1;
		}

		CBaseEntity *pEnemy = m_pOwner->GetEnemy();
		if ( pEnemy && HasNavCoverAtOrigin( m_pOwner->GetAbsOrigin(), GetEnemyEyePos( pEnemy ) ) )
			m_flSoldatDuckUntil = gpGlobals->curtime + RandomFloat( 0.65f, 1.15f );
	}
	else if ( doc == TACTICS_DOCTRINE_IRG )
	{
		m_bIrgAmbushReady = false;
		m_flIrgAmbushStartedAt = 0.0f;
		if ( m_vecLastPeekPos.DistToSqr( m_pOwner->GetAbsOrigin() ) <= 80.0f * 80.0f )
		{
			m_iIrgBurstsFromAngle++;
		}
		else
		{
			m_vecLastPeekPos = m_pOwner->GetAbsOrigin();
			m_iIrgBurstsFromAngle = 1;
		}
	}
	else if ( doc == TACTICS_DOCTRINE_USMC )
	{
		if ( m_vecLastPeekPos.DistToSqr( m_pOwner->GetAbsOrigin() ) <= 72.0f * 72.0f )
		{
			m_iUsmcBurstsFromPos++;
		}
		else
		{
			m_vecLastPeekPos = m_pOwner->GetAbsOrigin();
			m_iUsmcBurstsFromPos = 1;
		}
	}
}

int CAI_TacticsController::GetTacticalBurstOverride( int iDefaultBurst ) const
{
	if ( !m_pOwner || !UsesCustomDoctrine() )
		return iDefaultBurst;

	CBaseEntity *pEnemy = m_pOwner->GetEnemy();
	const float flDist = pEnemy ? (pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin()).Length() : 500.0f;

	switch ( GetEffectiveDoctrine() )
	{
	case TACTICS_DOCTRINE_SOLDAT:
		if ( m_flSuppression >= 65.0f )
			return 1;
		if ( flDist > 900.0f )
			return 2;
		if ( flDist > 250.0f )
			return RandomInt( 3, 4 );
		return RandomInt( 6, 8 );

	case TACTICS_DOCTRINE_IRG:
		if ( m_Role == TACTICAL_ROLE_OVERWATCH )
			return 1;
		if ( m_flSuppression >= 45.0f )
			return 2;
		if ( flDist > 850.0f )
			return RandomInt( 2, 3 );
		if ( flDist > 260.0f )
			return RandomInt( 3, 4 );
		return RandomInt( 5, 6 );

	case TACTICS_DOCTRINE_USMC:
		if ( m_Role == TACTICAL_ROLE_BREACHER )
			return (flDist < 360.0f) ? RandomInt( 1, 2 ) : 2;
		if ( m_Role == TACTICAL_ROLE_SUPPORT )
			return (m_flSuppression >= 65.0f) ? RandomInt( 3, 5 ) : RandomInt( 7, 11 );
		if ( m_flSuppression >= 65.0f )
			return 2;
		if ( flDist > 900.0f )
			return RandomInt( 2, 3 );
		if ( flDist > 300.0f )
			return RandomInt( 3, 5 );
		return RandomInt( 5, 7 );

	case TACTICS_DOCTRINE_REBEL:
		return RandomInt( 4, 6 );

	case TACTICS_DOCTRINE_REFUGEE:
		return RandomInt( 8, 15 );

	case TACTICS_DOCTRINE_COMBINE_OVERWATCH:
		return RandomInt( 3, 5 );

	default:
		return iDefaultBurst;
	}
}

bool CAI_TacticsController::ShouldUsePanicSpread() const
{
	return UsesCustomDoctrine() && (GetEffectiveDoctrine() == TACTICS_DOCTRINE_REFUGEE);
}

bool CAI_TacticsController::WantsTacticalCrouch() const
{
	if ( !m_pOwner || !UsesCustomDoctrine() )
		return false;
	if ( m_bMovingToGoal || m_pOwner->IsMoving() )
		return false;

	const float now = gpGlobals->curtime;
	if ( m_bHighLowKneeling )
		return true;
	if ( now < m_flSoldatDuckUntil )
		return true;
	if ( m_flSuppression >= 65.0f && now < m_flConcealUntil )
		return true;
	if ( m_ActivePosture == TACTIC_IRG_AMBUSH_HOLD || m_ActivePosture == TACTIC_USMC_SUPPRESSED )
		return true;
	if ( m_bAtGoal && m_bCrouchOnArrival &&
		 (m_ActivePosture == TACTIC_HOLD_COVER || m_ActivePosture == TACTIC_HOLD_ANGLE ||
		  m_ActivePosture == TACTIC_IRG_DIVERSION || m_ActivePosture == TACTIC_IRG_FLANK ||
		  m_ActivePosture == TACTIC_IRG_REPOSITION || m_ActivePosture == TACTIC_USMC_BASE_OF_FIRE ||
		  m_ActivePosture == TACTIC_USMC_BOUND || m_ActivePosture == TACTIC_USMC_FLANK) )
	{
		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
// Periodic Update (Called once per PrescheduleThink)
//-----------------------------------------------------------------------------
void CAI_TacticsController::Update()
{
	if ( !m_pOwner || !m_pOwner->IsAlive() )
	{
		OnKilled();
		return;
	}

	const float now = gpGlobals->curtime;
	const float dt = clamp( now - m_flLastThinkTime, 0.0f, 0.5f );
	m_flLastThinkTime = now;

	if ( !UsesCustomDoctrine() )
	{
		if ( m_ActivePosture != TACTIC_NONE || m_bMovingToGoal )
		{
			ReleaseActiveClaims();
			m_bMovingToGoal = false;
			m_ActivePosture = TACTIC_NONE;
		}
		return;
	}

	// Track damage burst decay
	const int curHP = m_pOwner->GetHealth();
	if ( m_iLastHealth > 0 && curHP < m_iLastHealth )
		m_flRecentDamage += (float)(m_iLastHealth - curHP);
	m_iLastHealth = curHP;
	m_flRecentDamage = MAX( 0.0f, m_flRecentDamage - 10.0f * dt );

	// Suppression decay (-12/s for Soldat, -14/s for IRG stealth reset)
	const TacticsDoctrine_t doc = GetEffectiveDoctrine();
	const float flDecayRate = (doc == TACTICS_DOCTRINE_IRG) ? 14.0f : ((doc == TACTICS_DOCTRINE_USMC) ? 13.0f : 12.0f);
	m_flSuppression = MAX( 0.0f, m_flSuppression - flDecayRate * dt );

	CBaseEntity *pEnemy = m_pOwner->GetEnemy();
	const bool bSeeing = (pEnemy && pEnemy->IsAlive() && m_pOwner->HasCondition( COND_SEE_ENEMY ));

	if ( bSeeing )
	{
		m_flLastSeenEnemyTime = now;
		m_vecLastEnemyLKP = m_pOwner->GetEnemyLKP();
		if ( !m_bWasSeeingEnemy && m_flLKPWatchUntil > now )
			m_flNextReactionFireAt = now + 0.08f; // crisp snap reaction on re-peek
		m_bWasSeeingEnemy = true;
	}
	else
	{
		if ( m_bWasSeeingEnemy && pEnemy && pEnemy->IsAlive() )
		{
			m_vecLastEnemyLKP = m_pOwner->GetEnemyLKP();
			if ( doc == TACTICS_DOCTRINE_SOLDAT || doc == TACTICS_DOCTRINE_IRG || doc == TACTICS_DOCTRINE_USMC )
				m_flLKPWatchUntil = now + RandomFloat( 2.5f, 4.0f );
		}
		m_bWasSeeingEnemy = false;

		// IRG re-arms ambush state if hidden out of sight for > 5s
		if ( doc == TACTICS_DOCTRINE_IRG && !m_bIrgAmbushReady && (now - m_flLastSeenEnemyTime) > 5.0f && m_flSuppression < 10.0f )
		{
			m_bIrgAmbushReady = true;
			m_iIrgBurstsFromAngle = 0;
		}
	}

	// Soldat dynamic high-low front-rank kneeling check
	if ( doc == TACTICS_DOCTRINE_SOLDAT )
		UpdateSoldatHighLowKneel( pEnemy );
	else if ( m_bHighLowKneeling )
	{
		m_bHighLowKneeling = false;
		m_bHighLowJustReleased = true;
	}

	// Overwatch squad telemetry tick
	if ( doc == TACTICS_DOCTRINE_COMBINE_OVERWATCH && m_pOwner->GetSquad() )
	{
		if ( pEnemy && pEnemy->IsAlive() )
			g_EZ2TacticsCoordinator.UpdateCombineTelemetry( m_pOwner->GetSquad(), pEnemy, bSeeing ? pEnemy->GetAbsOrigin() : m_pOwner->GetEnemyLKP(), bSeeing );
		g_EZ2TacticsCoordinator.TickCombineSquadNetwork( m_pOwner->GetSquad() );
	}

	// Refugee morale regeneration / outnumbered decay
	if ( doc == TACTICS_DOCTRINE_REFUGEE )
	{
		if ( bSeeing )
		{
			int nFriends = 1, nEnemies = 0;
			for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
			{
				CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
				if ( !pAI || !pAI->IsAlive() )
					continue;
				if ( pAI->GetAbsOrigin().DistToSqr( m_pOwner->GetAbsOrigin() ) > 700.0f * 700.0f )
					continue;
				Disposition_t disp = m_pOwner->IRelationType( pAI );
				if ( disp == D_LI )
					nFriends++;
				else if ( disp == D_HT )
					nEnemies++;
			}
			if ( nEnemies > nFriends )
				m_flBaseMorale = MAX( 0.0f, m_flBaseMorale - 10.0f * dt );
		}
		else
		{
			m_flBaseMorale = MIN( 100.0f, m_flBaseMorale + 5.0f * dt );
		}

		CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
		float flAura = (pPlayer && pPlayer->IsAlive() && pPlayer->GetAbsOrigin().DistToSqr( m_pOwner->GetAbsOrigin() ) <= 300.0f * 300.0f) ? 20.0f : 0.0f;
		m_flEffectiveMorale = clamp( m_flBaseMorale + flAura, 0.0f, 100.0f );
	}

	// Monitor active tactical navmesh movement
	if ( m_bMovingToGoal )
	{
		const Vector vecOff = m_pOwner->GetAbsOrigin() - m_vecTacticalGoal;
		const bool bArrived = (vecOff.Length2D() <= m_flArrivalTolerance && fabsf( vecOff.z ) < 72.0f);
		const bool bTimedOut = ((now - m_flGoalStartedTime) > 5.0f);

		if ( bArrived || bTimedOut || !m_pOwner->IsMoving() && (now - m_flGoalStartedTime) > 0.6f )
		{
			m_bMovingToGoal = false;
			m_bAtGoal = bArrived;
			if ( bArrived )
				m_flCoverEnterTime = now;
			if ( bArrived && m_bCrouchOnArrival )
				m_pOwner->DesireCrouch();
		}
	}

	// Draw 3D overlays when debug ConVars active
	if ( IsTacticsDebugEnabled() )
		DrawDebugOverlays( pEnemy );
}

bool CAI_TacticsController::ApplyTacticalMoveGoal()
{
	if ( !m_pOwner )
		return false;

	AI_NavGoal_t goal( GOALTYPE_LOCATION, m_vecTacticalGoal, (Activity)m_eMoveActivity, m_flArrivalTolerance );
	if ( !m_pOwner->GetNavigator()->SetGoal( goal ) )
		return false;

	m_pOwner->GetNavigator()->SetMovementActivity( (Activity)m_eMoveActivity );
	if ( m_vecFaceTarget != vec3_origin )
		m_pOwner->GetNavigator()->SetArrivalDirection( m_vecFaceTarget - m_vecTacticalGoal );
	return true;
}

bool CAI_TacticsController::StartTacticalTask( const Task_t * /*pTask*/ )
{
	return false;
}

TacticalAction_t CAI_TacticsController::BeginNavMove( const Vector &vecGoal, TacticalPosture_t posture, int moveAct, float flHold, float flClaim, bool bCrouchArrive, float flTol )
{
	const float now = gpGlobals->curtime;
	if ( m_bHighLowKneeling )
	{
		m_bHighLowKneeling = false;
		m_bHighLowJustReleased = true;
	}
	m_flSoldatDuckUntil = 0.0f;

	m_ActivePosture = posture;
	m_vecTacticalGoal = vecGoal;
	m_eMoveActivity = moveAct;
	m_flArrivalTolerance = flTol;
	m_bCrouchOnArrival = bCrouchArrive;
	m_bMovingToGoal = true;
	m_bAtGoal = false;
	m_flGoalStartedTime = now;
	m_flPostureHoldUntil = now + flHold;

	g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, vecGoal, posture, flClaim );
	m_pOwner->m_vecLastPosition = vecGoal;

	if ( posture == TACTIC_BOUNDING_FALLBACK || posture == TACTIC_GUERRILLA_FADE )
		return TACTIC_ACT_FALLBACK;
	if ( posture == TACTIC_IRG_REPOSITION )
		return TACTIC_ACT_FADE_REPOSITION;
	if ( posture == TACTIC_IRG_FLANK )
		return TACTIC_ACT_FLANK_STEALTH;
	if ( moveAct == ACT_RUN_AIM )
		return TACTIC_ACT_MOVE_AIM;
	if ( moveAct == ACT_WALK_AIM )
		return TACTIC_ACT_WALK_AIM;
	return TACTIC_ACT_MOVE_RUN;
}

//-----------------------------------------------------------------------------
// Navmesh Spatial Engine (Zero CAI_Network / Zero CAI_Hint)
//-----------------------------------------------------------------------------
bool CAI_TacticsController::ValidateReachableGoal( const Vector &vecGoal, float *outPathDist ) const
{
	if ( !m_pOwner )
		return false;

	dtNavMesh *pMesh = NULL;
	dtNavMeshQuery *pQuery = NULL;
	GetNavMeshAndQuery( m_pOwner, pMesh, pQuery );
	if ( !pQuery )
		return true;

	float sp[3], ep[3], nStart[3], nEnd[3];
	SourceToDetour( m_pOwner->GetAbsOrigin(), sp );
	SourceToDetour( vecGoal, ep );
	const float ext[3] = { 64.0f, 128.0f, 64.0f };

	const int caps = m_pOwner->CapabilitiesGet();
	CEZ2_NavFilter filter( (caps & bits_CAP_DOORS_GROUP) != 0, (caps & bits_CAP_MOVE_JUMP) != 0, m_pOwner, (caps & bits_CAP_MOVE_CLIMB) != 0 );

	dtPolyRef startRef = 0, endRef = 0;
	if ( dtStatusFailed( pQuery->findNearestPoly( sp, ext, &filter, &startRef, nStart ) ) || !startRef )
		return false;
	if ( dtStatusFailed( pQuery->findNearestPoly( ep, ext, &filter, &endRef, nEnd ) ) || !endRef )
		return false;

	dtPolyRef path[128];
	int nPath = 0;
	if ( dtStatusFailed( pQuery->findPath( startRef, endRef, nStart, nEnd, &filter, path, &nPath, 128 ) ) || nPath <= 0 )
		return false;

	if ( path[nPath - 1] != endRef )
	{
		float closest[3];
		bool bOver = false;
		if ( dtStatusFailed( pQuery->closestPointOnPoly( path[nPath - 1], ep, closest, &bOver ) ) )
			return false;
		Vector vEnd, vClosest;
		DetourToSource( ep, vEnd );
		DetourToSource( closest, vClosest );
		if ( vEnd.DistTo( vClosest ) > 64.0f )
			return false;
	}

	if ( outPathDist )
	{
		float sPath[64 * 3];
		int nStraight = 0;
		if ( dtStatusSucceed( pQuery->findStraightPath( nStart, nEnd, path, nPath, sPath, NULL, NULL, &nStraight, 64, 0 ) ) && nStraight > 0 )
		{
			float total = 0.0f;
			Vector prev;
			DetourToSource( &sPath[0], prev );
			for ( int i = 1; i < nStraight; ++i )
			{
				Vector cur;
				DetourToSource( &sPath[i * 3], cur );
				total += cur.DistTo( prev );
				prev = cur;
			}
			*outPathDist = total;
		}
		else
		{
			*outPathDist = m_pOwner->GetAbsOrigin().DistTo( vecGoal );
		}
	}

	return true;
}

bool CAI_TacticsController::FindTacticalNavCover(
	const Vector &vecSearchOrigin,
	const Vector &vecThreatEye,
	float flMinDist,
	float flMaxDist,
	Vector &outGoal,
	Vector &outPeekDir,
	bool &outCrouchCover,
	bool bPreferCloser,
	bool bAvoidForwardCone,
	const Vector *pEnemyFwd )
{
	if ( !m_pOwner )
		return false;

	std::vector<Vector> candidates;
	SampleNavPolysInRadius( m_pOwner, vecSearchOrigin, flMaxDist, candidates, 48 );

	// Augment with runtime dynamic navmesh cover spots (bIncludeBaked = false: zero CAI_Hint)
	std::vector<EZ2_CoverSpot_t> dynSpots;
	FindCoverSpotsAroundOrigin( vecSearchOrigin, vecThreatEye, flMaxDist, 16, dynSpots, false );
	for ( size_t i = 0; i < dynSpots.size(); ++i )
		candidates.push_back( dynSpots[i].vecPos );

	if ( candidates.empty() )
		return false;

	const Vector vecMyPos = m_pOwner->GetAbsOrigin();
	const float flCurThreatDist = vecMyPos.DistTo( vecThreatEye );

	Vector bestPos = vec3_origin;
	Vector bestPeek = Vector( 1, 0, 0 );
	bool bestCrouch = false;
	float bestScore = -1.0e9f;

	for ( size_t i = 0; i < candidates.size(); ++i )
	{
		const Vector &cand = candidates[i];
		const float flDistFromOrigin = cand.DistTo( vecSearchOrigin );
		if ( flDistFromOrigin < flMinDist * 0.45f || flDistFromOrigin > flMaxDist )
			continue;

		const float flThreatDist = cand.DistTo( vecThreatEye );
		if ( flThreatDist < 120.0f )
			continue;

		if ( g_EZ2TacticsCoordinator.IsPositionClaimedByOther( m_pOwner, cand, 108.0f ) )
			continue;

		if ( bAvoidForwardCone && pEnemyFwd )
		{
			Vector toCand = cand - vecThreatEye;
			toCand.z = 0.0f;
			if ( VectorNormalize( toCand ) > 0.1f && toCand.Dot( *pEnemyFwd ) > 0.78f && flThreatDist < 620.0f )
				continue;
		}

		// Candidate eye height (+60) & crouch height (+36) traces to EnemyEyePos
		const Vector vecCrouchEye = cand + Vector( 0, 0, 36.0f );
		const Vector vecStandEye = cand + Vector( 0, 0, 60.0f );

		trace_t trCrouch, trStand;
		CTraceFilterSimple traceFilter( m_pOwner, COLLISION_GROUP_NONE );
		UTIL_TraceLine( vecCrouchEye, vecThreatEye, MASK_SHOT_HULL, &traceFilter, &trCrouch );
		UTIL_TraceLine( vecStandEye, vecThreatEye, MASK_SHOT_HULL, &traceFilter, &trStand );

		const bool bCrouchBlocked = (trCrouch.fraction < 1.0f);
		const bool bStandClear = (trStand.fraction >= 1.0f);

		// Lateral +/-32u perpendicular step-out peek checks
		Vector dirToThreat = vecThreatEye - cand;
		dirToThreat.z = 0.0f;
		if ( VectorNormalize( dirToThreat ) < 0.01f )
			dirToThreat = Vector( 1, 0, 0 );
		Vector vecRight( dirToThreat.y, -dirToThreat.x, 0.0f );

		trace_t trLeft, trRight;
		UTIL_TraceLine( vecStandEye - vecRight * 32.0f, vecThreatEye, MASK_SHOT_HULL, &traceFilter, &trLeft );
		UTIL_TraceLine( vecStandEye + vecRight * 32.0f, vecThreatEye, MASK_SHOT_HULL, &traceFilter, &trRight );

		const bool bSidePeekClear = (trLeft.fraction >= 1.0f) || (trRight.fraction >= 1.0f);
		if ( !bCrouchBlocked && !bSidePeekClear )
			continue; // completely exposed point

		float flPathDist = 0.0f;
		if ( !ValidateReachableGoal( cand, &flPathDist ) )
			continue;

		float score = 0.0f;
		if ( bCrouchBlocked && bStandClear )
			score += 120.0f; // Ideal shoot-over waist cover
		else if ( bCrouchBlocked && bSidePeekClear )
			score += 105.0f; // Ideal corner peek cover
		else if ( bCrouchBlocked )
			score += 45.0f;  // Deep concealment

		if ( bPreferCloser )
			score += clamp( (flCurThreatDist - flThreatDist) * 0.15f, -50.0f, 80.0f );

		// Penalize huge detour pathing
		score -= flPathDist * 0.04f;

		if ( score > bestScore )
		{
			bestScore = score;
			bestPos = cand;
			bestCrouch = bCrouchBlocked;
			bestPeek = (trLeft.fraction >= 1.0f) ? -vecRight : ((trRight.fraction >= 1.0f) ? vecRight : dirToThreat);
		}
	}

	if ( bestScore < 0.0f )
		return false;

	outGoal = bestPos;
	outPeekDir = bestPeek;
	outCrouchCover = bestCrouch;
	return true;
}

bool CAI_TacticsController::FindNavFlankPosition( CBaseEntity *pEnemy, float flSideBias, Vector &outGoal, bool &outCrouchCover )
{
	if ( !m_pOwner || !pEnemy )
		return false;

	const Vector vecEnemyPos = pEnemy->GetAbsOrigin();
	const Vector vecEnemyEye = GetEnemyEyePos( pEnemy );
	const Vector vecEnemyFwd = GetEnemyForwardFlat( pEnemy );
	const Vector vecEnemyRight( vecEnemyFwd.y, -vecEnemyFwd.x, 0.0f );

	std::vector<Vector> candidates;
	SampleNavPolysInRadius( m_pOwner, vecEnemyPos, 850.0f, candidates, 56 );

	dtNavMesh *pMesh = NULL;
	dtNavMeshQuery *pQuery = NULL;
	GetNavMeshAndQuery( m_pOwner, pMesh, pQuery );
	const int caps = m_pOwner->CapabilitiesGet();
	CEZ2_NavFilter filter( (caps & bits_CAP_DOORS_GROUP) != 0, (caps & bits_CAP_MOVE_JUMP) != 0, m_pOwner, (caps & bits_CAP_MOVE_CLIMB) != 0 );

	Vector bestGoal = vec3_origin;
	float bestScore = -1.0e9f;

	for ( size_t i = 0; i < candidates.size(); ++i )
	{
		const Vector &cand = candidates[i];
		const float flDist = cand.DistTo( vecEnemyPos );
		if ( flDist < 220.0f || flDist > 850.0f )
			continue;

		Vector vecFromEnemy = cand - vecEnemyPos;
		vecFromEnemy.z = 0.0f;
		if ( VectorNormalize( vecFromEnemy ) < 0.1f )
			continue;

		// DotProduct between -0.5 and 0.35 relative to enemy forward
		const float flDot = vecFromEnemy.Dot( vecEnemyFwd );
		if ( flDot < -0.50f || flDot > 0.35f )
			continue;

		if ( g_EZ2TacticsCoordinator.IsPositionClaimedByOther( m_pOwner, cand, 130.0f ) )
			continue;

		// Verify path along navmesh does NOT walk straight across enemy's narrow forward cone (Dot > 0.75 within 600u)
		bool bRouteExposedToFront = false;
		if ( pQuery )
		{
			float sp[3], ep[3], nS[3], nE[3];
			SourceToDetour( m_pOwner->GetAbsOrigin(), sp );
			SourceToDetour( cand, ep );
			const float ext[3] = { 64.0f, 128.0f, 64.0f };
			dtPolyRef sR = 0, eR = 0;
			if ( dtStatusFailed( pQuery->findNearestPoly( sp, ext, &filter, &sR, nS ) ) || !sR )
				continue;
			if ( dtStatusFailed( pQuery->findNearestPoly( ep, ext, &filter, &eR, nE ) ) || !eR )
				continue;

			dtPolyRef polyPath[128];
			int nPoly = 0;
			if ( dtStatusFailed( pQuery->findPath( sR, eR, nS, nE, &filter, polyPath, &nPoly, 128 ) ) || nPoly <= 0 )
				continue;

			float sPath[64 * 3];
			int nStr = 0;
			if ( dtStatusSucceed( pQuery->findStraightPath( nS, nE, polyPath, nPoly, sPath, NULL, NULL, &nStr, 64, 0 ) ) )
			{
				for ( int w = 0; w < nStr; ++w )
				{
					Vector wp;
					DetourToSource( &sPath[w * 3], wp );
					if ( wp.DistTo( vecEnemyPos ) <= 600.0f )
					{
						Vector dir = wp - vecEnemyPos;
						dir.z = 0.0f;
						if ( VectorNormalize( dir ) > 0.1f && dir.Dot( vecEnemyFwd ) > 0.75f )
						{
							if ( HasClearTraceMask( wp + Vector( 0, 0, 56.0f ), vecEnemyEye, m_pOwner, pEnemy ) )
							{
								bRouteExposedToFront = true;
								break;
							}
						}
					}
				}
			}
		}
		else if ( !ValidateReachableGoal( cand ) )
		{
			continue;
		}

		if ( bRouteExposedToFront )
			continue;

		float score = 80.0f - fabsf( flDot ) * 40.0f;
		if ( flSideBias != 0.0f )
		{
			float sideDot = vecFromEnemy.Dot( vecEnemyRight );
			if ( sideDot * flSideBias > 0.0f )
				score += 35.0f;
		}
		if ( HasClearTraceMask( cand + Vector( 0, 0, 58.0f ), vecEnemyEye, m_pOwner, pEnemy ) )
			score += 25.0f;
		score -= cand.DistTo( m_pOwner->GetAbsOrigin() ) * 0.03f;

		if ( score > bestScore )
		{
			bestScore = score;
			bestGoal = cand;
		}
	}

	if ( bestScore < 0.0f )
		return false;

	outGoal = bestGoal;
	outCrouchCover = IsOccludedShotHull( bestGoal + Vector( 0, 0, 36.0f ), vecEnemyEye, m_pOwner, pEnemy );
	return true;
}

bool CAI_TacticsController::FindNavFallbackArea( CBaseEntity *pEnemy, float flMinGain, float flMaxDist, Vector &outGoal, bool &outCrouchCover )
{
	if ( !m_pOwner || !pEnemy )
		return false;

	const Vector vecMe = m_pOwner->GetAbsOrigin();
	const Vector vecEnemyEye = GetEnemyEyePos( pEnemy );
	Vector vecAway = vecMe - pEnemy->GetAbsOrigin();
	vecAway.z = 0.0f;
	if ( VectorNormalize( vecAway ) < 0.1f )
		vecAway = Vector( -1, 0, 0 );

	const float flCurDist = vecMe.DistTo( pEnemy->GetAbsOrigin() );
	std::vector<Vector> candidates;
	SampleNavPolysInRadius( m_pOwner, vecMe + vecAway * 260.0f, flMaxDist, candidates, 48 );

	Vector bestPos = vec3_origin;
	float bestScore = -1.0e9f;
	bool bestCrouch = true;

	for ( size_t i = 0; i < candidates.size(); ++i )
	{
		const Vector &cand = candidates[i];
		const float flDistToEnemy = cand.DistTo( pEnemy->GetAbsOrigin() );
		if ( flDistToEnemy < flCurDist + flMinGain )
			continue;
		if ( cand.DistTo( vecMe ) > flMaxDist )
			continue;
		if ( g_EZ2TacticsCoordinator.IsPositionClaimedByOther( m_pOwner, cand, 100.0f ) )
			continue;
		if ( !ValidateReachableGoal( cand ) )
			continue;

		bool bDestOccludedStand = IsOccludedShotHull( cand + Vector( 0, 0, 58.0f ), vecEnemyEye, m_pOwner, pEnemy );
		bool bDestOccludedCrouch = IsOccludedShotHull( cand + Vector( 0, 0, 36.0f ), vecEnemyEye, m_pOwner, pEnemy );
		Vector vecMid = (vecMe + cand) * 0.5f;
		bool bPathOccluded = IsOccludedShotHull( vecMid + Vector( 0, 0, 52.0f ), vecEnemyEye, m_pOwner, pEnemy );

		float score = (flDistToEnemy - flCurDist) * 0.25f;
		if ( bDestOccludedCrouch )
			score += 80.0f;
		if ( bDestOccludedStand )
			score += 60.0f;
		if ( bPathOccluded )
			score += 50.0f;

		if ( score > bestScore )
		{
			bestScore = score;
			bestPos = cand;
			bestCrouch = bDestOccludedCrouch;
		}
	}

	if ( bestScore < 0.0f )
		return false;

	outGoal = bestPos;
	outCrouchCover = bestCrouch;
	return true;
}

bool CAI_TacticsController::FindNavSafeHavenArea( const Vector &vecCivPos, const Vector &vecThreatPos, Vector &outGoal )
{
	if ( !m_pOwner )
		return false;

	Vector vecAway = vecCivPos - vecThreatPos;
	vecAway.z = 0.0f;
	if ( VectorNormalize( vecAway ) < 0.1f )
		vecAway = Vector( 1, 0, 0 );

	std::vector<Vector> candidates;
	SampleNavPolysInRadius( m_pOwner, vecCivPos + vecAway * 420.0f, 800.0f, candidates, 52 );

	Vector bestPos = vec3_origin;
	float bestScore = -1.0e9f;
	const Vector vecThreatEye = vecThreatPos + Vector( 0, 0, 58.0f );

	for ( size_t i = 0; i < candidates.size(); ++i )
	{
		const Vector &cand = candidates[i];
		const float flDistThreat = cand.DistTo( vecThreatPos );
		const float flDistCiv = cand.DistTo( vecCivPos );
		if ( flDistThreat < 350.0f || flDistCiv < 140.0f || flDistCiv > 1100.0f )
			continue;
		if ( !ValidateReachableGoal( cand ) )
			continue;

		bool bOccludedStand = IsOccludedShotHull( cand + Vector( 0, 0, 60.0f ), vecThreatEye, m_pOwner );
		bool bOccludedCrouch = IsOccludedShotHull( cand + Vector( 0, 0, 36.0f ), vecThreatEye, m_pOwner );
		if ( !bOccludedStand && !bOccludedCrouch )
			continue;

		// Favor rooms / tight alleys (nearby walls on >= 2 cardinal sides within 180u)
		int nWalls = 0;
		const Vector dirs[4] = { Vector(180,0,0), Vector(-180,0,0), Vector(0,180,0), Vector(0,-180,0) };
		for ( int d = 0; d < 4; ++d )
		{
			if ( IsOccludedShotHull( cand + Vector( 0, 0, 48.0f ), cand + Vector( 0, 0, 48.0f ) + dirs[d], m_pOwner ) )
				nWalls++;
		}

		float score = (bOccludedStand ? 100.0f : 60.0f) + (float)nWalls * 25.0f + MIN( flDistThreat, 1200.0f ) * 0.08f - flDistCiv * 0.04f;
		if ( score > bestScore )
		{
			bestScore = score;
			bestPos = cand;
		}
	}

	if ( bestScore < 0.0f )
		return false;

	outGoal = bestPos;
	return true;
}

bool CAI_TacticsController::FindNavBlindCornerCover( CBaseEntity *pEnemy, Vector &outGoal, Vector &outFaceTarget )
{
	if ( !m_pOwner || !pEnemy )
		return false;

	const Vector vecEnemyPos = pEnemy->GetAbsOrigin();
	const Vector vecEnemyEye = GetEnemyEyePos( pEnemy );
	std::vector<Vector> candidates;
	SampleNavPolysInRadius( m_pOwner, vecEnemyPos, 460.0f, candidates, 40 );

	Vector bestPos = vec3_origin;
	float bestScore = -1.0e9f;

	for ( size_t i = 0; i < candidates.size(); ++i )
	{
		const Vector &cand = candidates[i];
		const float flDistEnemy = cand.DistTo( vecEnemyPos );
		if ( flDistEnemy < 110.0f || flDistEnemy > 440.0f )
			continue;
		if ( g_EZ2TacticsCoordinator.IsPositionClaimedByOther( m_pOwner, cand, 84.0f ) )
			continue;

		if ( !IsOccludedShotHull( cand + Vector( 0, 0, 40.0f ), vecEnemyEye, m_pOwner, pEnemy ) )
			continue;

		float flPathDist = 0.0f;
		if ( !ValidateReachableGoal( cand, &flPathDist ) )
			continue;

		float score = 100.0f - fabsf( flDistEnemy - 260.0f ) * 0.25f - flPathDist * 0.05f;
		if ( score > bestScore )
		{
			bestScore = score;
			bestPos = cand;
		}
	}

	if ( bestScore < 0.0f )
		return false;

	outGoal = bestPos;
	outFaceTarget = vecEnemyEye;
	return true;
}

//-----------------------------------------------------------------------------
// Soldat Helpers (Armor Support & Tiered Citizen Rules)
//-----------------------------------------------------------------------------
CBaseEntity *CAI_TacticsController::FindNearbyFriendlyT72( float flMaxDist ) const
{
	if ( !m_pOwner )
		return NULL;

	const float flMaxSqr = flMaxDist * flMaxDist;
	const Vector vecMe = m_pOwner->GetAbsOrigin();
	CBaseEntity *pEnt = NULL;
	CBaseEntity *pBest = NULL;
	float flBestD2 = flMaxSqr;

	while ( (pEnt = gEntList.FindEntityByClassname( pEnt, "npc_t72" )) != NULL )
	{
		if ( !pEnt->IsAlive() )
			continue;
		if ( m_pOwner->IRelationType( pEnt ) == D_HT )
			continue;

		float d2 = vecMe.DistToSqr( pEnt->GetAbsOrigin() );
		if ( d2 <= flBestD2 )
		{
			flBestD2 = d2;
			pBest = pEnt;
		}
	}
	return pBest;
}

bool CAI_TacticsController::IsInsideTankMuzzleCone( CBaseEntity *pTank, const Vector &vecTestPos ) const
{
	if ( !pTank || !pTank->IsAlive() )
		return false;

	Vector vecTankFwd;
	pTank->GetVectors( &vecTankFwd, NULL, NULL );
	vecTankFwd.z = 0.0f;
	if ( VectorNormalize( vecTankFwd ) < 0.1f )
		return false;

	Vector vecFromTank = vecTestPos - pTank->GetAbsOrigin();
	vecFromTank.z = 0.0f;
	const float flDist = VectorNormalize( vecFromTank );
	if ( flDist > 500.0f || flDist < 20.0f )
		return false;

	return (vecFromTank.Dot( vecTankFwd ) > 0.85f);
}

bool CAI_TacticsController::FindTankFlankCover( CBaseEntity *pTank, CBaseEntity *pEnemy, Vector &outGoal, bool &outCrouch )
{
	if ( !m_pOwner || !pTank )
		return false;

	Vector vecTankFwd, vecTankRight;
	pTank->GetVectors( &vecTankFwd, &vecTankRight, NULL );
	vecTankFwd.z = 0.0f;
	vecTankRight.z = 0.0f;
	VectorNormalize( vecTankFwd );
	VectorNormalize( vecTankRight );

	const float flSide = (m_pOwner->entindex() & 1) ? 1.0f : -1.0f;
	const float flOffsets[2] = { flSide, -flSide };
	const Vector vecThreatEye = pEnemy ? GetEnemyEyePos( pEnemy ) : (pTank->GetAbsOrigin() + vecTankFwd * 600.0f + Vector( 0, 0, 48.0f ));

	for ( int s = 0; s < 2; ++s )
	{
		Vector vecAnchor = pTank->GetAbsOrigin() - vecTankFwd * 150.0f + vecTankRight * (flOffsets[s] * 280.0f);
		Vector vecPeekDir;
		if ( FindTacticalNavCover( vecAnchor, vecThreatEye, 40.0f, 220.0f, outGoal, vecPeekDir, outCrouch ) )
		{
			if ( !IsInsideTankMuzzleCone( pTank, outGoal ) )
				return true;
		}
		Vector vecSnapped;
		if ( SnapPointToNavMesh( vecAnchor, vecSnapped, 128.0f, m_pOwner ) &&
			 !IsInsideTankMuzzleCone( pTank, vecSnapped ) &&
			 !g_EZ2TacticsCoordinator.IsPositionClaimedByOther( m_pOwner, vecSnapped, 110.0f ) &&
			 ValidateReachableGoal( vecSnapped ) )
		{
			outGoal = vecSnapped;
			outCrouch = false;
			return true;
		}
	}
	return false;
}

CBaseEntity *CAI_TacticsController::SelectSoldatPriorityTarget( CBaseEntity *pCurrentEnemy, CBaseEntity *pTank )
{
	if ( !m_pOwner )
		return pCurrentEnemy;

	CBaseEntity *pBest = pCurrentEnemy;
	float flBestPriority = 0.0f;

	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
		if ( !pAI || !pAI->IsAlive() )
			continue;

		// Anti-armor & tank flanker prioritization
		if ( m_pOwner->IRelationType( pAI ) == D_HT && m_pOwner->HasCondition( COND_SEE_ENEMY ) )
		{
			if ( pTank )
			{
				if ( IsAntiArmorThreat( pAI ) && pAI->GetAbsOrigin().DistToSqr( m_pOwner->GetAbsOrigin() ) <= 1400.0f * 1400.0f )
				{
					if ( 100.0f > flBestPriority )
					{
						flBestPriority = 100.0f;
						pBest = pAI;
					}
				}
				Vector vecTankFwd = GetEnemyForwardFlat( pTank );
				Vector vecToThreat = pAI->GetAbsOrigin() - pTank->GetAbsOrigin();
				float dTank = vecToThreat.Length2D();
				VectorNormalize( vecToThreat );
				if ( dTank < 420.0f && vecToThreat.Dot( vecTankFwd ) < 0.25f && 80.0f > flBestPriority )
				{
					flBestPriority = 80.0f;
					pBest = pAI;
				}
			}
		}

		// Protect unarmed citizens & armed group01/group02 citizens
		if ( FClassnameIs( pAI, "npc_citizen" ) && m_pOwner->IRelationType( pAI ) != D_HT )
		{
			const bool bProtected = (!IsArmedCitizen( pAI ) || GetCitizenModelGroup( pAI ) <= 2);
			if ( bProtected && pAI->GetAbsOrigin().DistToSqr( m_pOwner->GetAbsOrigin() ) <= 800.0f * 800.0f )
			{
				CBaseEntity *pCivThreat = pAI->GetEnemy();
				if ( pCivThreat && pCivThreat->IsAlive() && m_pOwner->IRelationType( pCivThreat ) == D_HT &&
					 pCivThreat->GetAbsOrigin().DistToSqr( pAI->GetAbsOrigin() ) <= 520.0f * 520.0f )
				{
					if ( 70.0f > flBestPriority )
					{
						flBestPriority = 70.0f;
						pBest = pCivThreat;
					}
				}
			}
		}
	}

	if ( pBest && pBest != pCurrentEnemy )
		m_pOwner->UpdateEnemyMemory( pBest, pBest->GetAbsOrigin() );

	return pBest;
}

bool CAI_TacticsController::CheckCitizenSeparationRepulsion( Vector &outEscapeGoal )
{
	if ( !m_pOwner )
		return false;

	const Vector vecMe = m_pOwner->GetAbsOrigin();
	const float flRepulseSqr = 180.0f * 180.0f;

	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
		if ( !pAI || !pAI->IsAlive() || !FClassnameIs( pAI, "npc_citizen" ) )
			continue;

		// Apply < 180u separation repulsion ONLY toward armed group03+ rebels (shaky truce)
		if ( !IsArmedCitizen( pAI ) || GetCitizenModelGroup( pAI ) < 3 )
			continue;

		Vector vecDiff = vecMe - pAI->GetAbsOrigin();
		vecDiff.z = 0.0f;
		if ( vecDiff.LengthSqr() < flRepulseSqr )
		{
			if ( VectorNormalize( vecDiff ) < 0.1f )
				vecDiff = Vector( 1, 0, 0 );
			Vector vecCand = vecMe + vecDiff * 210.0f;
			Vector vecSnapped;
			if ( SnapPointToNavMesh( vecCand, vecSnapped, 96.0f, m_pOwner ) && ValidateReachableGoal( vecSnapped ) )
			{
				outEscapeGoal = vecSnapped;
				return true;
			}
		}
	}
	return false;
}

TacticalAction_t CAI_TacticsController::EvaluateSoldatEscort( CBaseEntity *pEnemy )
{
	if ( !m_pOwner )
		return TACTIC_ACT_NONE;

	// If Soldat is already actively assigned an unarmed citizen escort, update escort progress
	CBaseEntity *pAssignedCit = NULL;
	Vector vecHaven = vec3_origin;
	if ( g_EZ2TacticsCoordinator.GetEscortAssignment( m_pOwner, &pAssignedCit, &vecHaven ) && pAssignedCit )
	{
		CAI_BaseNPC *pCitNPC = pAssignedCit->MyNPCPointer();
		if ( !pCitNPC || !pCitNPC->IsAlive() || pCitNPC->GetActiveWeapon() != NULL )
		{
			g_EZ2TacticsCoordinator.ReleaseCivilianEscort( m_pOwner );
			return TACTIC_ACT_NONE;
		}

		// Citizen reached safe haven away from gunfire -> release escort cleanly
		if ( pCitNPC->GetAbsOrigin().DistTo( vecHaven ) < 140.0f )
		{
			g_EZ2TacticsCoordinator.ReleaseCivilianEscort( m_pOwner );
			return TACTIC_ACT_NONE;
		}

		GuideUnarmedCitizenToHaven( m_pOwner, pCitNPC, vecHaven );

		// Soldat screens between enemy & citizen, moving alongside toward safe haven
		Vector vecThreatPos = pEnemy ? pEnemy->GetAbsOrigin() : (pCitNPC->GetAbsOrigin() + Vector( 400, 0, 0 ));
		Vector vecScreenDir = vecThreatPos - pCitNPC->GetAbsOrigin();
		vecScreenDir.z = 0.0f;
		if ( VectorNormalize( vecScreenDir ) < 0.1f )
			vecScreenDir = Vector( 1, 0, 0 );

		Vector vecBodyguardSpot = pCitNPC->GetAbsOrigin() + SafeNormalized( vecHaven - pCitNPC->GetAbsOrigin() ) * 140.0f + vecScreenDir * 80.0f;
		Vector vecSnapped;
		if ( SnapPointToNavMesh( vecBodyguardSpot, vecSnapped, 128.0f, m_pOwner ) &&
			 m_pOwner->GetAbsOrigin().DistTo( vecSnapped ) > 120.0f &&
			 ValidateReachableGoal( vecSnapped ) )
		{
			m_vecFaceTarget = vecThreatPos;
			return BeginNavMove( vecSnapped, TACTIC_ESCORT_CIVILIAN, ACT_RUN_AIM, 2.0f, 3.0f, false, 72.0f );
		}

		if ( pEnemy && m_pOwner->HasCondition( COND_SEE_ENEMY ) && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 ) )
		{
			m_ActivePosture = TACTIC_ESCORT_CIVILIAN;
			return TACTIC_ACT_FIRE_BURST;
		}
		return TACTIC_ACT_NONE;
	}

	// Scan for an unclaimed unarmed citizen in combat danger
	if ( !pEnemy )
		return TACTIC_ACT_NONE;

	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
		if ( !pAI || !pAI->IsAlive() || !FClassnameIs( pAI, "npc_citizen" ) )
			continue;
		if ( m_pOwner->IRelationType( pAI ) == D_HT || pAI->GetActiveWeapon() != NULL )
			continue;
		if ( pAI->GetAbsOrigin().DistToSqr( m_pOwner->GetAbsOrigin() ) > 750.0f * 750.0f )
			continue;
		if ( g_EZ2TacticsCoordinator.IsUnarmedCitizenAlreadyEscorted( pAI, m_pOwner, 220.0f ) )
			continue;

		Vector vecNewHaven;
		if ( FindNavSafeHavenArea( pAI->GetAbsOrigin(), pEnemy->GetAbsOrigin(), vecNewHaven ) )
		{
			if ( g_EZ2TacticsCoordinator.TryClaimCivilianEscort( m_pOwner, pAI, vecNewHaven ) )
			{
				GuideUnarmedCitizenToHaven( m_pOwner, pAI, vecNewHaven );
				m_ActivePosture = TACTIC_ESCORT_CIVILIAN;
				return BeginNavMove( vecNewHaven, TACTIC_ESCORT_CIVILIAN, ACT_RUN_AIM, 2.2f, 4.0f, false, 80.0f );
			}
		}
	}

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// Soldat Nav Cover & High-Low Firing Line Helpers
//-----------------------------------------------------------------------------
bool CAI_TacticsController::HasNavCoverAtOrigin( const Vector &vecPos, const Vector &vecThreatEye ) const
{
	if ( !m_pOwner )
		return false;

	if ( IsOccludedShotHull( vecPos + Vector( 0, 0, 36.0f ), vecThreatEye, m_pOwner ) )
		return true;

	Vector dirToThreat = vecThreatEye - vecPos;
	dirToThreat.z = 0.0f;
	if ( VectorNormalize( dirToThreat ) > 0.01f )
	{
		Vector vecRight( dirToThreat.y, -dirToThreat.x, 0.0f );
		if ( IsOccludedShotHull( vecPos + Vector( 0, 0, 52.0f ) + vecRight * 28.0f, vecThreatEye, m_pOwner ) ||
			 IsOccludedShotHull( vecPos + Vector( 0, 0, 52.0f ) - vecRight * 28.0f, vecThreatEye, m_pOwner ) )
		{
			return true;
		}
	}

	return false;
}

void CAI_TacticsController::UpdateSoldatHighLowKneel( CBaseEntity *pEnemy )
{
	if ( !m_pOwner || GetEffectiveDoctrine() != TACTICS_DOCTRINE_SOLDAT )
	{
		if ( m_bHighLowKneeling )
		{
			m_bHighLowKneeling = false;
			m_bHighLowJustReleased = true;
		}
		return;
	}

	const float now = gpGlobals->curtime;
	const bool bValidCombat = (pEnemy && pEnemy->IsAlive() && m_pOwner->GetState() == NPC_STATE_COMBAT);
	const float flEnemyDist = bValidCombat ? m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() ) : 9999.0f;

	if ( !bValidCombat || m_bMovingToGoal || m_pOwner->IsMoving() || flEnemyDist < 145.0f )
	{
		if ( m_bHighLowKneeling )
		{
			m_bHighLowKneeling = false;
			m_bHighLowJustReleased = true;
		}
		return;
	}

	Vector vecToEnemy = pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin();
	vecToEnemy.z = 0.0f;
	if ( VectorNormalize( vecToEnemy ) < 0.01f )
		return;
	const Vector vecRight( vecToEnemy.y, -vecToEnemy.x, 0.0f );
	const Vector vecEnemyEye = GetEnemyEyePos( pEnemy );

	bool bNeedKneel = false;
	const std::vector<CAI_TacticsController *> &ctrls = g_EZ2TacticsCoordinator.GetControllers();
	for ( size_t i = 0; i < ctrls.size(); ++i )
	{
		CAI_TacticsController *pRear = ctrls[i];
		if ( !pRear || pRear == this || !pRear->m_pOwner || !pRear->m_pOwner->IsAlive() )
			continue;
		if ( pRear->GetEffectiveDoctrine() != TACTICS_DOCTRINE_SOLDAT )
			continue;
		if ( pRear->IsHighLowKneeling() )
			continue;
		if ( m_pOwner->GetSquad() && pRear->m_pOwner->GetSquad() && m_pOwner->GetSquad() != pRear->m_pOwner->GetSquad() )
			continue;

		const Vector vecDelta = pRear->m_pOwner->GetAbsOrigin() - m_pOwner->GetAbsOrigin();
		if ( fabsf( vecDelta.z ) > 36.0f )
			continue;

		const float flBehind = -(vecDelta.x * vecToEnemy.x + vecDelta.y * vecToEnemy.y);
		if ( flBehind < 45.0f || flBehind > 260.0f )
			continue;

		const float flLateral = fabsf( vecDelta.x * vecRight.x + vecDelta.y * vecRight.y );
		if ( flLateral > 52.0f )
			continue;

		const bool bRearEngaging = pRear->m_pOwner->HasCondition( COND_SEE_ENEMY ) ||
								   pRear->m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 ) ||
								   pRear->m_ActivePosture == TACTIC_HOLD_COVER ||
								   pRear->m_ActivePosture == TACTIC_HOLD_ANGLE;
		if ( !bRearEngaging )
			continue;

		if ( HasClearTraceMask( pRear->m_pOwner->GetAbsOrigin() + Vector( 0, 0, 58.0f ), vecEnemyEye, pRear->m_pOwner, m_pOwner ) )
		{
			bNeedKneel = true;
			break;
		}
	}

	if ( bNeedKneel )
	{
		m_bHighLowKneeling = true;
		m_bHighLowJustReleased = false;
		m_flHighLowHoldUntil = now + 1.0f;
		m_pOwner->DesireCrouch();
	}
	else if ( m_bHighLowKneeling )
	{
		if ( now < m_flHighLowHoldUntil )
		{
			m_pOwner->DesireCrouch();
		}
		else
		{
			m_bHighLowKneeling = false;
			m_bHighLowJustReleased = true;
		}
	}
}

//-----------------------------------------------------------------------------
// DOCTRINE 1: Post-War Military Remnants (npc_soldat)
//-----------------------------------------------------------------------------
TacticalAction_t CAI_TacticsController::EvaluateSoldatDoctrine( CBaseEntity *pEnemy )
{
	const float now = gpGlobals->curtime;

	// 1. Check Combined-Arms Armor Protocol (npc_t72 within 1200u)
	CBaseEntity *pTank = FindNearbyFriendlyT72( 1200.0f );
	if ( pTank )
	{
		float hpPct = (float)pTank->GetHealth() / (float)MAX( 1, pTank->GetMaxHealth() );
		const bool bTankHealthy = (hpPct >= 0.30f);

		if ( m_bArmorSupportActive && !bTankHealthy )
		{
			// Tank crippled < 30% HP -> immediate fallback
			m_bArmorSupportActive = false;
			m_flFallbackActiveUntil = now + 4.5f;
			Vector vecFall;
			bool bCr = true;
			if ( pEnemy && FindNavFallbackArea( pEnemy, 200.0f, 550.0f, vecFall, bCr ) )
				return BeginNavMove( vecFall, TACTIC_BOUNDING_FALLBACK, ACT_RUN, 3.5f, 4.5f, bCr );
		}

		m_bArmorSupportActive = bTankHealthy;
		m_hSupportTank = pTank;
		m_flLastTankHealthPct = hpPct;

		if ( bTankHealthy )
		{
			// Strictly avoid tank's forward muzzle cone!
			if ( IsInsideTankMuzzleCone( pTank, m_pOwner->GetAbsOrigin() ) )
			{
				Vector vecFlank;
				bool bCr = false;
				if ( FindTankFlankCover( pTank, pEnemy, vecFlank, bCr ) )
					return BeginNavMove( vecFlank, TACTIC_ARMOR_SUPPORT, ACT_RUN_AIM, 2.5f, 3.5f, bCr );
			}
		}
	}
	else
	{
		if ( m_bArmorSupportActive )
		{
			// Tank was destroyed! Immediately pull back to cover
			m_bArmorSupportActive = false;
			m_hSupportTank = NULL;
			m_flFallbackActiveUntil = now + 4.5f;
			Vector vecFall;
			bool bCr = true;
			if ( pEnemy && FindNavFallbackArea( pEnemy, 220.0f, 600.0f, vecFall, bCr ) )
				return BeginNavMove( vecFall, TACTIC_BOUNDING_FALLBACK, ACT_RUN, 3.5f, 4.5f, bCr );
		}
		m_hSupportTank = NULL;
	}

	// 2. Prioritize anti-armor / tank-flanking / protected-civilian threats
	pEnemy = SelectSoldatPriorityTarget( pEnemy, m_bArmorSupportActive ? pTank : NULL );
	if ( !pEnemy )
		return TACTIC_ACT_NONE;

	// 3. Unarmed citizen single-Soldat escort protocol
	TacticalAction_t escortAct = EvaluateSoldatEscort( pEnemy );
	if ( escortAct != TACTIC_ACT_NONE )
		return escortAct;

	// 4. Shaky truce: armed group03+ separation repulsion (< 180u)
	Vector vecRepulseGoal;
	if ( CheckCitizenSeparationRepulsion( vecRepulseGoal ) )
		return BeginNavMove( vecRepulseGoal, TACTIC_RELOCATE, ACT_RUN_AIM, 1.5f, 2.5f, false );

	const bool bSeen = m_pOwner->HasCondition( COND_SEE_ENEMY );
	const bool bCanShoot = bSeen && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 );
	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );
	const Vector vecThreatEye = GetEnemyEyePos( pEnemy );
	const bool bInCover = HasNavCoverAtOrigin( m_pOwner->GetAbsOrigin(), vecThreatEye );

	// 5. Suppression threshold (>= 65): move into cover if exposed, otherwise hunker low
	if ( m_flSuppression >= 65.0f && now < m_flConcealUntil )
	{
		if ( !bInCover )
		{
			Vector vecCov, vecPeek;
			bool bCr = true;
			if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 600.0f, vecCov, vecPeek, bCr ) )
				return BeginNavMove( vecCov, TACTIC_CONCEALED, ACT_RUN, 2.2f, 3.5f, true );
		}
		m_ActivePosture = TACTIC_CONCEALED;
		m_pOwner->DesireCrouch();
		return TACTIC_ACT_HIDE_CROUCH;
	}

	// 6. Reload behind cover if clip exhausted
	CBaseCombatWeapon *pWep = m_pOwner->GetActiveWeapon();
	if ( pWep && pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0 )
	{
		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 550.0f, vecCov, vecPeek, bCr ) )
			return BeginNavMove( vecCov, TACTIC_HOLD_COVER, ACT_RUN, 2.5f, 3.5f, true );
		return TACTIC_ACT_RELOAD_COVER;
	}

	// 7. Periodic 1.0s threat-balance bounding fallback check
	if ( now >= m_flNextThreatBalanceCheck )
	{
		m_flNextThreatBalanceCheck = now + 1.0f;
		float flThreatRatio = 1.0f;
		int nPeak = 1, nAlive = 1;
		g_EZ2TacticsCoordinator.EvaluateSoldatThreatBalance( this, flThreatRatio, nPeak, nAlive );
		const bool bHeavyLosses = (nPeak >= 3 && (float)nAlive < (float)nPeak * 0.60f);

		if ( (flThreatRatio > 1.8f || bHeavyLosses) && (!m_bArmorSupportActive || m_flLastTankHealthPct < 0.30f) )
			m_flFallbackActiveUntil = now + 4.0f;
	}

	CAI_TacticsController *pBuddy = g_EZ2TacticsCoordinator.FindBuddySoldat( this, 600.0f );

	if ( now < m_flFallbackActiveUntil )
	{
		// Bounding fallback: buddy covers while partner retreats 200-400u
		bool bBuddyMoving = (pBuddy && pBuddy->m_bMovingToGoal);
		if ( !bBuddyMoving || (m_pOwner->entindex() & 1) == 0 )
		{
			Vector vecFall;
			bool bCr = true;
			if ( FindNavFallbackArea( pEnemy, 200.0f, 400.0f, vecFall, bCr ) )
				return BeginNavMove( vecFall, TACTIC_BOUNDING_FALLBACK, ACT_RUN_AIM, 3.0f, 3.5f, bCr );
		}
		if ( bCanShoot )
		{
			m_ActivePosture = TACTIC_BOUNDING_FALLBACK;
			return TACTIC_ACT_FIRE_BURST;
		}
	}

	// 8. Armor shock advance: stay on tank's flank and push when healthy T-72 is engaged
	if ( m_bArmorSupportActive && pTank )
	{
		float flTankDist = m_pOwner->GetAbsOrigin().DistTo( pTank->GetAbsOrigin() );
		if ( flTankDist > 420.0f || flTankDist < 160.0f )
		{
			Vector vecFlankCov;
			bool bCr = false;
			if ( FindTankFlankCover( pTank, pEnemy, vecFlankCov, bCr ) )
				return BeginNavMove( vecFlankCov, TACTIC_ARMOR_SUPPORT, ACT_RUN_AIM, 2.5f, 3.5f, bCr );
		}
	}

	// 9. Cover-first discipline: if standing exposed in open mid/long range, seek nav cover before trading prolonged fire
	const bool bBuddyMoving = (pBuddy && pBuddy->m_bMovingToGoal);
	if ( !bInCover && !m_bArmorSupportActive && flDist >= 250.0f && !(bBuddyMoving && bCanShoot) )
	{
		Vector vecCov, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 700.0f, vecCov, vecPeek, bCr ) )
		{
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecCov, TACTIC_HOLD_COVER, ACT_RUN_AIM, 2.8f, 4.0f, bCr );
		}
	}

	// 10. Duck behind cover briefly between bursts instead of staying standing-exposed
	if ( now < m_flSoldatDuckUntil && bInCover && !m_bHighLowKneeling && flDist > 220.0f )
	{
		m_ActivePosture = TACTIC_HOLD_COVER;
		m_pOwner->DesireCrouch();
		return TACTIC_ACT_HIDE_CROUCH;
	}

	// 11. Shoot-and-Scoot: >= 2 consecutive peeks from same spot -> relocate >= 160u
	if ( m_iConsecutivePeeksSameSpot >= 2 )
	{
		Vector vecNewCov, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 160.0f, 750.0f, vecNewCov, vecPeek, bCr ) &&
			 vecNewCov.DistTo( m_vecLastPeekPos ) >= 160.0f )
		{
			m_iConsecutivePeeksSameSpot = 0;
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecNewCov, TACTIC_RELOCATE, ACT_RUN_AIM, 3.0f, 4.0f, bCr );
		}
	}

	// 12. LKP Angle Holding (2.5-4.0s watch window + 0.08s snap reaction)
	if ( !bSeen && now < m_flLKPWatchUntil )
	{
		m_ActivePosture = TACTIC_HOLD_ANGLE;
		m_vecFaceTarget = m_vecLastEnemyLKP + Vector( 0, 0, 48.0f );
		m_bCrouchOnArrival = (flDist > 450.0f) || bInCover;
		return TACTIC_ACT_HOLD_LKP;
	}

	// 13. Range-Tiered Engagement
	if ( flDist > 900.0f )
	{
		// Long range: crouch & 2-round controlled bursts
		m_pOwner->DesireCrouch();
		if ( bCanShoot && now >= m_flNextReactionFireAt )
		{
			m_ActivePosture = TACTIC_HOLD_COVER;
			return TACTIC_ACT_FIRE_BURST;
		}
	}
	else if ( flDist < 250.0f )
	{
		// Close quarters: step back while delivering 6-8 round bursts
		Vector vecBack;
		bool bCr = false;
		if ( FindNavFallbackArea( pEnemy, 120.0f, 260.0f, vecBack, bCr ) )
			return BeginNavMove( vecBack, TACTIC_RELOCATE, ACT_RUN_AIM, 1.8f, 2.5f, false );

		if ( bCanShoot )
		{
			m_ActivePosture = TACTIC_HOLD_COVER;
			return TACTIC_ACT_FIRE_BURST;
		}
	}
	else
	{
		// Mid range (250-900u): cover buddy or fire controlled burst from cover
		if ( bCanShoot && now >= m_flNextReactionFireAt )
		{
			m_ActivePosture = TACTIC_HOLD_COVER;
			return TACTIC_ACT_FIRE_BURST;
		}
	}

	// Fallback cover seek if we still cannot shoot
	if ( !bCanShoot && !bBuddyMoving )
	{
		Vector vecCov, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 700.0f, vecCov, vecPeek, bCr ) )
			return BeginNavMove( vecCov, TACTIC_HOLD_COVER, ACT_RUN_AIM, 3.0f, 4.0f, bCr );
	}

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// DOCTRINE 2: Organized Lambda Resistance (group03+ Rebels + Melee Ambushers)
//-----------------------------------------------------------------------------
bool CAI_TacticsController::CheckRebelBuddyRescue( CBaseEntity *pEnemy )
{
	if ( !m_pOwner )
		return false;

	const Vector vecMe = m_pOwner->GetAbsOrigin();
	for ( size_t i = 0; i < g_EZ2TacticsCoordinator.GetControllers().size(); ++i )
	{
		CAI_TacticsController *pOther = g_EZ2TacticsCoordinator.GetControllers()[i];
		if ( !pOther || pOther == this || !pOther->m_pOwner || !pOther->m_pOwner->IsAlive() )
			continue;
		if ( pOther->GetEffectiveDoctrine() != TACTICS_DOCTRINE_REBEL )
			continue;
		if ( vecMe.DistToSqr( pOther->m_pOwner->GetAbsOrigin() ) > 700.0f * 700.0f )
			continue;

		float hpPct = (float)pOther->m_pOwner->GetHealth() / (float)MAX( 1, pOther->m_pOwner->GetMaxHealth() );
		CBaseCombatWeapon *pWep = pOther->m_pOwner->GetActiveWeapon();
		bool bReloading = (pWep && pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0);
		if ( hpPct < 0.35f || bReloading || pOther->m_flRecentDamage > 20.0f )
			return true;
	}
	return false;
}

bool CAI_TacticsController::IsTargetDistractedOrVulnerable( CBaseEntity *pEnemy ) const
{
	if ( !m_pOwner || !pEnemy )
		return false;

	if ( pEnemy->GetHealth() < (pEnemy->GetMaxHealth() * 0.35f) )
		return true;

	// Turned away from us?
	Vector vecEnemyFwd = GetEnemyForwardFlat( pEnemy );
	Vector vecToMe = m_pOwner->GetAbsOrigin() - pEnemy->GetAbsOrigin();
	vecToMe.z = 0.0f;
	if ( VectorNormalize( vecToMe ) > 0.1f && vecToMe.Dot( vecEnemyFwd ) < 0.0f )
		return true;

	CAI_BaseNPC *pEnemyNPC = pEnemy->MyNPCPointer();
	if ( pEnemyNPC )
	{
		CBaseCombatWeapon *pWep = pEnemyNPC->GetActiveWeapon();
		if ( pWep && pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0 )
			return true;
	}
	return false;
}

TacticalAction_t CAI_TacticsController::EvaluateRebelMeleeAmbush( CBaseEntity *pEnemy )
{
	if ( !m_pOwner || !pEnemy )
		return TACTIC_ACT_NONE;

	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );
	const bool bHeavilyDamaged = (m_flRecentDamage > 30.0f) || ((float)m_pOwner->GetHealth() / (float)MAX( 1, m_pOwner->GetMaxHealth() ) < 0.35f);

	// Retreat around corner if heavily wounded
	if ( bHeavilyDamaged )
	{
		Vector vecFall;
		bool bCr = true;
		if ( FindNavFallbackArea( pEnemy, 180.0f, 500.0f, vecFall, bCr ) )
			return BeginNavMove( vecFall, TACTIC_GUERRILLA_FADE, ACT_RUN, 3.0f, 3.5f, true );
	}

	// Check if gun-armed squadmates are distracting the enemy
	bool bDistractedBySquad = IsTargetDistractedOrVulnerable( pEnemy );
	if ( !bDistractedBySquad && m_pOwner->GetSquad() )
	{
		AISquadIter_t iter;
		for ( CAI_BaseNPC *pM = m_pOwner->GetSquad()->GetFirstMember( &iter ); pM; pM = m_pOwner->GetSquad()->GetNextMember( &iter ) )
		{
			if ( pM != m_pOwner && pM->IsAlive() && pM->GetActiveWeapon() && !IsMeleeWeaponEntity( pM->GetActiveWeapon() ) && pM->HasCondition( COND_SEE_ENEMY ) )
			{
				bDistractedBySquad = true;
				break;
			}
		}
	}

	// Ambush window: enemy <= 350u OR distracted within 480u -> sprint in for CQC strike!
	if ( flDist <= 350.0f || (bDistractedBySquad && flDist <= 480.0f) )
	{
		m_ActivePosture = TACTIC_MELEE_AMBUSH_STRIKE;
		if ( flDist <= 78.0f )
			return TACTIC_ACT_MELEE_STRIKE;
		m_eMoveActivity = ACT_RUN;
		return TACTIC_ACT_CHASE;
	}

	// Otherwise hug blind corner out of enemy LOS
	Vector vecCorner, vecFace;
	if ( FindNavBlindCornerCover( pEnemy, vecCorner, vecFace ) )
	{
		m_vecFaceTarget = vecFace;
		if ( m_pOwner->GetAbsOrigin().DistTo( vecCorner ) > 72.0f )
			return BeginNavMove( vecCorner, TACTIC_MELEE_AMBUSH_WAIT, ACT_RUN, 3.0f, 4.0f, true );

		m_ActivePosture = TACTIC_MELEE_AMBUSH_WAIT;
		m_pOwner->DesireCrouch();
		return TACTIC_ACT_MELEE_AMBUSH_WAIT;
	}

	return TACTIC_ACT_NONE;
}

TacticalAction_t CAI_TacticsController::EvaluateRebelDoctrine( CBaseEntity *pEnemy )
{
	CBaseCombatWeapon *pWep = m_pOwner->GetActiveWeapon();
	if ( !pWep )
		return TACTIC_ACT_NONE;

	// CQC Melee gate for melee-armed group03+
	if ( IsMeleeWeaponEntity( pWep ) )
		return EvaluateRebelMeleeAmbush( pEnemy );

	const float now = gpGlobals->curtime;
	const bool bSeen = m_pOwner->HasCondition( COND_SEE_ENEMY );
	const bool bCanShoot = bSeen && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 );
	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );

	// 1. Guerrilla Fade: > 20 damage in last 2s OR holding same cover > 6.0s
	if ( m_flRecentDamage > 20.0f || (now - m_flCoverEnterTime > 6.0f && bSeen) )
	{
		Vector vecNewCov, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), GetEnemyEyePos( pEnemy ), 160.0f, 750.0f, vecNewCov, vecPeek, bCr ) ||
			 FindNavFallbackArea( pEnemy, 150.0f, 500.0f, vecNewCov, bCr ) )
		{
			m_flRecentDamage = 0.0f;
			m_flCoverEnterTime = now;
			return BeginNavMove( vecNewCov, TACTIC_GUERRILLA_FADE, ACT_RUN, 3.0f, 4.0f, bCr );
		}
	}

	// 2. Buddy Rescue: cover hurt/reloading/pinned Resistance comrade
	if ( CheckRebelBuddyRescue( pEnemy ) && bCanShoot )
	{
		m_ActivePosture = TACTIC_FIX_BY_FIRE;
		return TACTIC_ACT_FIRE_BURST;
	}

	// 3. Opportunistic Surge: advance 150-250u when enemy is vulnerable/turned away
	if ( IsTargetDistractedOrVulnerable( pEnemy ) && flDist > 260.0f )
	{
		Vector vecMid = m_pOwner->GetAbsOrigin() + SafeNormalized( pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin() ) * 210.0f;
		Vector vecSurgeCov, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( vecMid, GetEnemyEyePos( pEnemy ), 60.0f, 240.0f, vecSurgeCov, vecPeek, bCr, true ) )
			return BeginNavMove( vecSurgeCov, TACTIC_SURGE, ACT_RUN_AIM, 2.5f, 3.5f, bCr );
	}

	// 4. Fix-and-Flank Assignment (max 2 fixers per squad; others flank 60-135 deg)
	bool bCanBeFixer = !m_pOwner->GetSquad() || g_EZ2TacticsCoordinator.CanClaimRebelFixerSlot( m_pOwner->GetSquad(), m_pOwner );
	if ( m_ActivePosture == TACTIC_FIX_BY_FIRE )
		bCanBeFixer = true;

	if ( !bCanBeFixer )
	{
		Vector vecFlank;
		bool bCr = false;
		float side = (m_pOwner->entindex() & 1) ? 1.0f : -1.0f;
		if ( FindNavFlankPosition( pEnemy, side, vecFlank, bCr ) )
			return BeginNavMove( vecFlank, TACTIC_FLANK, ACT_RUN, 4.0f, 5.0f, bCr );
	}

	// Fixers cap peek exposure <= 1.2s
	if ( bCanShoot )
	{
		if ( m_flPeekStartTime <= 0.0f )
			m_flPeekStartTime = now;
		if ( (now - m_flPeekStartTime) > 1.2f )
		{
			m_flPeekStartTime = 0.0f;
			m_ActivePosture = TACTIC_FIX_BY_FIRE;
			m_pOwner->DesireCrouch();
			return TACTIC_ACT_HIDE_CROUCH;
		}
		m_ActivePosture = TACTIC_FIX_BY_FIRE;
		g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_FIX_BY_FIRE, 2.0f );
		return TACTIC_ACT_FIRE_BURST;
	}
	m_flPeekStartTime = 0.0f;

	// Otherwise seek navmesh cover
	Vector vecCov, vecPeek;
	bool bCr = false;
	if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), GetEnemyEyePos( pEnemy ), 140.0f, 650.0f, vecCov, vecPeek, bCr ) )
		return BeginNavMove( vecCov, TACTIC_FIX_BY_FIRE, ACT_RUN, 3.0f, 4.0f, bCr );

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// DOCTRINE 3: Armed Refugees & Rioters (group01/group02)
//-----------------------------------------------------------------------------
bool CAI_TacticsController::ComputeCivilianCentroid( Vector &outCentroid, int &outCount, float flRadius ) const
{
	outCentroid = vec3_origin;
	outCount = 0;
	if ( !m_pOwner )
		return false;

	const Vector vecMe = m_pOwner->GetAbsOrigin();
	const float flR2 = flRadius * flRadius;

	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
		if ( !pAI || !pAI->IsAlive() || pAI == m_pOwner || !FClassnameIs( pAI, "npc_citizen" ) )
			continue;
		if ( vecMe.DistToSqr( pAI->GetAbsOrigin() ) > flR2 )
			continue;
		outCentroid += pAI->GetAbsOrigin();
		outCount++;
	}

	if ( outCount == 0 )
		return false;

	outCentroid /= (float)outCount;
	return true;
}

TacticalAction_t CAI_TacticsController::EvaluateRefugeeMeleeRiot( CBaseEntity *pEnemy )
{
	if ( !m_pOwner || !pEnemy )
		return TACTIC_ACT_NONE;

	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );
	const Vector vecMe = m_pOwner->GetAbsOrigin();

	int nNearbyArmedAllies = 0;
	for ( int i = 0; i < g_AI_Manager.NumAIs(); ++i )
	{
		CAI_BaseNPC *pAI = g_AI_Manager.AccessAIs()[i];
		if ( !pAI || !pAI->IsAlive() || pAI == m_pOwner )
			continue;
		if ( m_pOwner->IRelationType( pAI ) == D_LI && pAI->GetActiveWeapon() != NULL && vecMe.DistToSqr( pAI->GetAbsOrigin() ) <= 250.0f * 250.0f )
			nNearbyArmedAllies++;
	}

	// Reckless mob rush if close (< 400u) with >= 2 armed allies
	if ( flDist < 400.0f && nNearbyArmedAllies >= 2 )
	{
		m_ActivePosture = TACTIC_MELEE_RIOT_RUSH;
		if ( flDist <= 78.0f )
			return TACTIC_ACT_MELEE_STRIKE;
		m_eMoveActivity = ACT_RUN;
		return TACTIC_ACT_CHASE;
	}

	// Outgunned at long range -> panic-flee
	if ( flDist >= 400.0f || m_flEffectiveMorale < 35.0f )
	{
		m_ActivePosture = TACTIC_ROUT;
		return TACTIC_ACT_ROUT;
	}

	return TACTIC_ACT_NONE;
}

TacticalAction_t CAI_TacticsController::EvaluateRefugeeDoctrine( CBaseEntity *pEnemy )
{
	CBaseCombatWeapon *pWep = m_pOwner->GetActiveWeapon();
	if ( !pWep )
		return TACTIC_ACT_NONE;

	// CQC Melee Rioter branch
	if ( IsMeleeWeaponEntity( pWep ) )
		return EvaluateRefugeeMeleeRiot( pEnemy );

	const float now = gpGlobals->curtime;

	// 1. Startle hesitation on first combat contact (0.35-0.75s)
	if ( !m_bFirstContactTriggered )
	{
		m_bFirstContactTriggered = true;
		m_flStartleUntil = now + RandomFloat( 0.35f, 0.75f );
		m_hFixatedEnemy = pEnemy;
		m_flFixationUntil = now + 4.0f;
	}

	if ( now < m_flStartleUntil )
	{
		m_ActivePosture = TACTIC_PANIC_SPRAY;
		m_vecFaceTarget = GetEnemyEyePos( pEnemy );
		return TACTIC_ACT_HOLD_LKP;
	}

	// 2. Tunnel Vision: lock onto fixated enemy for 4.0s
	CBaseEntity *pFixated = m_hFixatedEnemy.Get();
	if ( pFixated && pFixated->IsAlive() && now < m_flFixationUntil )
	{
		if ( pFixated != pEnemy )
		{
			m_pOwner->SetEnemy( pFixated );
			pEnemy = pFixated;
		}
	}
	else
	{
		m_hFixatedEnemy = pEnemy;
		m_flFixationUntil = now + 4.0f;
	}

	// 3. Morale collapse (< 25) -> Rout 3.5-6.0s until morale >= 40
	if ( m_flEffectiveMorale < 25.0f )
	{
		if ( m_flRoutUntil < now )
			m_flRoutUntil = now + RandomFloat( 3.5f, 6.0f );
	}
	if ( now < m_flRoutUntil && m_flEffectiveMorale < 40.0f )
	{
		m_ActivePosture = TACTIC_ROUT;
		return TACTIC_ACT_ROUT;
	}

	const bool bSeen = m_pOwner->HasCondition( COND_SEE_ENEMY );
	const bool bCanShoot = bSeen && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 );
	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );

	// 4. Panic Spray while backpedaling when pressured close
	if ( bCanShoot )
	{
		if ( flDist < 420.0f )
		{
			Vector vecFall;
			bool bCr = false;
			if ( FindNavFallbackArea( pEnemy, 120.0f, 340.0f, vecFall, bCr ) )
				return BeginNavMove( vecFall, TACTIC_PANIC_SPRAY, ACT_RUN_AIM, 2.0f, 3.0f, bCr );
		}
		m_ActivePosture = TACTIC_PANIC_SPRAY;
		return TACTIC_ACT_FIRE_BURST;
	}

	// 5. Herd Clustering: bias cover search toward friendly civilian centroid (96-160u)
	Vector vecSearchOrigin = m_pOwner->GetAbsOrigin();
	Vector vecCentroid;
	int nPeers = 0;
	if ( ComputeCivilianCentroid( vecCentroid, nPeers, 550.0f ) && nPeers > 0 )
		vecSearchOrigin = (vecSearchOrigin + vecCentroid) * 0.5f;

	Vector vecCov, vecPeek;
	bool bCr = true;
	if ( FindTacticalNavCover( vecSearchOrigin, GetEnemyEyePos( pEnemy ), 96.0f, 550.0f, vecCov, vecPeek, bCr ) )
		return BeginNavMove( vecCov, TACTIC_PANIC_SPRAY, ACT_RUN, 2.8f, 3.5f, true );

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// DOCTRINE 4: Combine Overwatch (npc_combine_s)
//-----------------------------------------------------------------------------
int CAI_TacticsController::GetOverwatchElementIndex() const
{
	if ( !m_pOwner || !m_pOwner->GetSquad() )
		return (m_pOwner ? (m_pOwner->entindex() & 1) : 0);

	int idx = 0;
	AISquadIter_t iter;
	for ( CAI_BaseNPC *pM = m_pOwner->GetSquad()->GetFirstMember( &iter ); pM; pM = m_pOwner->GetSquad()->GetNextMember( &iter ) )
	{
		if ( pM == m_pOwner )
			return (idx & 1);
		if ( pM->IsAlive() )
			idx++;
	}
	return 0;
}

TacticalAction_t CAI_TacticsController::EvaluateCombineOverwatchDoctrine( CBaseEntity *pEnemy )
{
	const float now = gpGlobals->curtime;
	CAI_Squad *pSquad = m_pOwner->GetSquad();
	CombineSquadNetwork_t *pNet = pSquad ? g_EZ2TacticsCoordinator.GetCombineNetwork( pSquad, true ) : NULL;

	// Predictive intercept position using shared telemetry velocity
	Vector vecPredTargetPos = pEnemy->GetAbsOrigin();
	if ( pNet && pNet->hPrimaryEnemy.Get() == pEnemy )
	{
		vecPredTargetPos = pNet->vecSharedTargetPos + pNet->vecSharedTargetVel * 1.5f;
	}

	const bool bSeen = m_pOwner->HasCondition( COND_SEE_ENEMY );
	const bool bCanShoot = bSeen && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 );
	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );
	const bool bShotgunner = (m_Role == TACTICAL_ROLE_BREACHER);
	const bool bElite = (m_Role == TACTICAL_ROLE_OVERWATCH);

	// 1. Flush & Pin Protocol when enemy has stayed behind cover > 2.5s
	if ( pNet && pNet->flTargetCoverDuration > 2.5f )
	{
		if ( pNet->hFlushUnit.Get() == m_pOwner && now >= pNet->flNextFlushTime )
		{
			if ( m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK2 ) )
			{
				pNet->flNextFlushTime = now + (bElite ? 3.2f : 5.0f);
				m_ActivePosture = TACTIC_OVERWATCH_FLUSH;
				m_vecFaceTarget = pNet->vecSharedTargetPos;
				return TACTIC_ACT_FLUSH_GRENADE;
			}
			if ( bElite && now >= m_flNextAltFireCheck )
			{
				// Trigger faster AR2 ball opportunity on Elites (-35% cadence)
				m_flNextAltFireCheck = now + 2.6f;
				m_ActivePosture = TACTIC_OVERWATCH_FLUSH;
				m_vecFaceTarget = pNet->vecSharedTargetPos;
				return TACTIC_ACT_FLUSH_ALTFIRE;
			}
		}

		if ( pNet->hPinLeftUnit.Get() == m_pOwner || pNet->hPinRightUnit.Get() == m_pOwner )
		{
			float side = (pNet->hPinLeftUnit.Get() == m_pOwner) ? -1.0f : 1.0f;
			Vector vecPinGoal;
			bool bCr = false;
			if ( FindNavFlankPosition( pEnemy, side, vecPinGoal, bCr ) )
				return BeginNavMove( vecPinGoal, TACTIC_OVERWATCH_PIN, ACT_RUN_AIM, 3.2f, 4.0f, false );
		}
	}

	// 2. Relentless Breach when enemy is < 35% HP, reloading, or fleeing
	if ( IsTargetDistractedOrVulnerable( pEnemy ) && flDist < 950.0f )
	{
		m_ActivePosture = TACTIC_OVERWATCH_BREACH;
		m_eMoveActivity = ACT_RUN_AIM;
		return (flDist < 180.0f && bCanShoot) ? TACTIC_ACT_FIRE_BURST : TACTIC_ACT_CHASE;
	}

	// 3. Sub-Role: Shotgunner rushes cover-to-cover aggressively to < 300u
	if ( bShotgunner && flDist > 300.0f )
	{
		Vector vecRushOrigin = m_pOwner->GetAbsOrigin() + SafeNormalized( vecPredTargetPos - m_pOwner->GetAbsOrigin() ) * 260.0f;
		Vector vecCov, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( vecRushOrigin, GetEnemyEyePos( pEnemy ), 60.0f, 260.0f, vecCov, vecPeek, bCr, true ) )
			return BeginNavMove( vecCov, TACTIC_OVERWATCH_BOUND, ACT_RUN_AIM, 2.5f, 3.2f, false );

		m_ActivePosture = TACTIC_OVERWATCH_BREACH;
		m_eMoveActivity = ACT_RUN_AIM;
		return TACTIC_ACT_CHASE;
	}

	// 4. Sub-Role: Elite holds dominant sightline suppression (ACT_WALK_AIM)
	if ( bElite )
	{
		if ( bCanShoot )
		{
			m_ActivePosture = TACTIC_OVERWATCH_SUPPRESS;
			return TACTIC_ACT_FIRE_BURST;
		}
		Vector vecBoundGoal, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin() + SafeNormalized( vecPredTargetPos - m_pOwner->GetAbsOrigin() ) * 200.0f,
			 GetEnemyEyePos( pEnemy ), 80.0f, 360.0f, vecBoundGoal, vecPeek, bCr, true ) )
		{
			return BeginNavMove( vecBoundGoal, TACTIC_OVERWATCH_SUPPRESS, ACT_WALK_AIM, 2.8f, 3.5f, false );
		}
	}

	// 5. Fearless Fire-and-Advance (Alpha / Bravo alternating elements)
	const int myElement = GetOverwatchElementIndex();
	const int activeBoundElem = pNet ? pNet->iBoundElement : (m_pOwner->entindex() & 1);
	const bool bMyTurnToBound = (myElement == activeBoundElem);

	if ( bMyTurnToBound && flDist > 260.0f )
	{
		Vector vecStepAnchor = m_pOwner->GetAbsOrigin() + SafeNormalized( vecPredTargetPos - m_pOwner->GetAbsOrigin() ) * 230.0f;
		Vector vecBoundGoal, vecPeek;
		bool bCr = false;
		if ( FindTacticalNavCover( vecStepAnchor, GetEnemyEyePos( pEnemy ), 80.0f, 240.0f, vecBoundGoal, vecPeek, bCr, true ) )
			return BeginNavMove( vecBoundGoal, TACTIC_OVERWATCH_BOUND, ACT_RUN_AIM, 2.8f, 3.5f, false );
	}

	if ( bCanShoot )
	{
		m_ActivePosture = TACTIC_OVERWATCH_SUPPRESS;
		g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_OVERWATCH_SUPPRESS, 2.0f );
		return TACTIC_ACT_FIRE_BURST;
	}

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// DOCTRINE 5: IRG Guerrilla Fighters (npc_irg)
// Blends Soldat marksmanship/composure with asymmetric ambush, diversion & flank-fade
//-----------------------------------------------------------------------------
TacticalAction_t CAI_TacticsController::EvaluateIrgDoctrine( CBaseEntity *pEnemy )
{
	if ( !m_pOwner || !pEnemy )
		return TACTIC_ACT_NONE;

	const float now = gpGlobals->curtime;
	const bool bSeen = m_pOwner->HasCondition( COND_SEE_ENEMY );
	const bool bCanShoot = bSeen && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 );
	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );
	const Vector vecThreatEye = GetEnemyEyePos( pEnemy );
	const Vector vecEnemyFwd = GetEnemyForwardFlat( pEnemy );
	const bool bInCover = HasNavCoverAtOrigin( m_pOwner->GetAbsOrigin(), vecThreatEye );
	const bool bBreacher = (m_Role == TACTICAL_ROLE_BREACHER);
	const bool bOverwatch = (m_Role == TACTICAL_ROLE_OVERWATCH);

	// 1. Clip empty -> pull back into cover to reload cleanly
	CBaseCombatWeapon *pWep = m_pOwner->GetActiveWeapon();
	if ( pWep && pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0 )
	{
		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 140.0f, 600.0f, vecCov, vecPeek, bCr, false, true, &vecEnemyFwd ) ||
			 FindNavFallbackArea( pEnemy, 160.0f, 520.0f, vecCov, bCr ) )
		{
			return BeginNavMove( vecCov, TACTIC_IRG_REPOSITION, ACT_RUN, 2.5f, 3.5f, true );
		}
		return TACTIC_ACT_RELOAD_COVER;
	}

	// 2. Hit-and-Run Fade / Early Break-Contact
	// Break angle after 1-2 bursts (1 for crossbow overwatch), on suppression >= 45, or damage > 18
	const int nBurstLimit = bOverwatch ? 1 : 2;
	const bool bOverExposed = (m_flSuppression >= 45.0f) || (m_flRecentDamage > 18.0f) || (m_iIrgBurstsFromAngle >= nBurstLimit);
	if ( bOverExposed && now >= m_flIrgNextShiftAt )
	{
		Vector vecNewCov, vecPeek;
		bool bCr = true;
		bool bFound = FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 180.0f, 750.0f, vecNewCov, vecPeek, bCr, false, true, &vecEnemyFwd );
		if ( bFound && vecNewCov.DistTo( m_pOwner->GetAbsOrigin() ) < 160.0f )
			bFound = false;

		if ( !bFound )
			bFound = FindNavFallbackArea( pEnemy, 160.0f, 550.0f, vecNewCov, bCr );

		if ( bFound )
		{
			m_iIrgBurstsFromAngle = 0;
			m_flRecentDamage = 0.0f;
			m_flIrgNextShiftAt = now + RandomFloat( 3.2f, 5.2f );
			m_flCoverEnterTime = now;
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecNewCov, TACTIC_IRG_REPOSITION, ACT_RUN, 2.6f, 4.0f, bCr );
		}
	}

	// 3. Concealed Ambush Hold & Coordinated Trigger
	if ( m_bIrgAmbushReady )
	{
		if ( m_flIrgAmbushStartedAt <= 0.0f )
			m_flIrgAmbushStartedAt = now;

		Vector vecFromEnemy = m_pOwner->GetAbsOrigin() - pEnemy->GetAbsOrigin();
		vecFromEnemy.z = 0.0f;
		const float flDotEnemyLook = (VectorNormalize( vecFromEnemy ) > 0.1f) ? vecFromEnemy.Dot( vecEnemyFwd ) : 1.0f;
		const bool bEnemyLookingAtMe = (flDotEnemyLook > 0.72f);

		CAI_Squad *pSquad = m_pOwner->GetSquad();
		const bool bFlankerReady = pSquad ? g_EZ2TacticsCoordinator.HasIrgActiveFlankerInPosition( pSquad, m_pOwner, pEnemy ) : false;
		const bool bTargetVulnerable = IsTargetDistractedOrVulnerable( pEnemy );

		// Optimal ambush killzone depends on weapon role
		const float flIdealRange = bBreacher ? 320.0f : (bOverwatch ? 950.0f : 650.0f);
		const bool bShouldSpring =
			(flDist < 220.0f) ||
			(bSeen && bEnemyLookingAtMe && !bInCover) ||
			(bTargetVulnerable && bCanShoot) ||
			(bFlankerReady && bCanShoot) ||
			(bCanShoot && flDist <= flIdealRange && (now - m_flIrgAmbushStartedAt) > 1.8f);

		if ( bShouldSpring )
		{
			m_bIrgAmbushReady = false;
			m_flIrgAmbushStartedAt = 0.0f;
			m_flIrgSurpriseBonusUntil = now + 2.5f;
			m_ActivePosture = TACTIC_IRG_DIVERSION;
			return TACTIC_ACT_FIRE_BURST;
		}

		// Hold or sneak into a concealed ambush cover/blind-corner out of enemy sight cone
		if ( !bInCover || (bSeen && bEnemyLookingAtMe) )
		{
			Vector vecAmbushCov, vecPeek;
			bool bCr = true;
			if ( FindNavBlindCornerCover( pEnemy, vecAmbushCov, vecPeek ) && !bOverwatch )
			{
				m_vecFaceTarget = vecThreatEye;
				return BeginNavMove( vecAmbushCov, TACTIC_IRG_AMBUSH_HOLD, ACT_WALK_AIM, 2.5f, 4.0f, true );
			}
			if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 650.0f, vecAmbushCov, vecPeek, bCr, false, true, &vecEnemyFwd ) )
			{
				m_vecFaceTarget = vecThreatEye;
				return BeginNavMove( vecAmbushCov, TACTIC_IRG_AMBUSH_HOLD, ACT_WALK_AIM, 2.5f, 4.0f, true );
			}
		}

		m_ActivePosture = TACTIC_IRG_AMBUSH_HOLD;
		m_vecFaceTarget = vecThreatEye;
		m_pOwner->DesireCrouch();
		return TACTIC_ACT_AMBUSH_HOLD;
	}

	// 4. Opportunistic Punish when enemy is reloading, hurt, or turned away
	if ( IsTargetDistractedOrVulnerable( pEnemy ) )
	{
		if ( bCanShoot && (!bBreacher || flDist < 420.0f) )
		{
			m_ActivePosture = m_bIrgIsDiversion ? TACTIC_IRG_DIVERSION : TACTIC_IRG_FLANK;
			return TACTIC_ACT_FIRE_BURST;
		}
		if ( bBreacher && flDist > 340.0f )
		{
			Vector vecFlankGoal;
			bool bCr = false;
			if ( FindNavFlankPosition( pEnemy, m_flIrgLastFlankSide, vecFlankGoal, bCr ) )
				return BeginNavMove( vecFlankGoal, TACTIC_IRG_FLANK, ACT_RUN, 2.6f, 4.0f, bCr );
		}
	}

	// 5. Squad Diversion vs. Stealth Flank Coordination
	CAI_Squad *pSquad = m_pOwner->GetSquad();
	int nDiversions = 0, nFlankers = 0;
	bool bWantDiversion = true;
	if ( pSquad )
		bWantDiversion = g_EZ2TacticsCoordinator.ShouldIrgBeDiversion( pSquad, m_pOwner, nDiversions, nFlankers );

	if ( bBreacher && nFlankers < 2 && pSquad && pSquad->NumMembers() >= 2 )
		bWantDiversion = false;
	if ( bOverwatch )
		bWantDiversion = true;

	m_bIrgIsDiversion = bWantDiversion;

	if ( !bWantDiversion )
	{
		// Flanker role: route outside enemy narrow sight cone to strike from an offset vector
		Vector vecFromEnemy = m_pOwner->GetAbsOrigin() - pEnemy->GetAbsOrigin();
		vecFromEnemy.z = 0.0f;
		const float flDotEnemy = (VectorNormalize( vecFromEnemy ) > 0.1f) ? vecFromEnemy.Dot( vecEnemyFwd ) : 1.0f;

		if ( flDotEnemy > 0.40f || (bBreacher && flDist > 400.0f) || (!bCanShoot && flDist > 260.0f) )
		{
			Vector vecFlankGoal;
			bool bCr = true;
			if ( FindNavFlankPosition( pEnemy, m_flIrgLastFlankSide, vecFlankGoal, bCr ) )
			{
				m_flIrgLastFlankSide = -m_flIrgLastFlankSide;
				m_vecFaceTarget = vecThreatEye;
				return BeginNavMove( vecFlankGoal, TACTIC_IRG_FLANK, ACT_RUN, 3.0f, 4.5f, bCr );
			}
		}

		if ( bCanShoot )
		{
			m_ActivePosture = TACTIC_IRG_FLANK;
			g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_IRG_FLANK, 2.0f );
			return TACTIC_ACT_FIRE_BURST;
		}
	}

	// 6. Diversion / Overwatch Anchor: never linger exposed in the open; shoot from nav cover & shift periodically
	if ( !bInCover && flDist > 240.0f )
	{
		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 700.0f, vecCov, vecPeek, bCr, false, true, &vecEnemyFwd ) )
		{
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecCov, TACTIC_IRG_DIVERSION, ACT_RUN_AIM, 2.6f, 4.0f, bCr );
		}
	}

	// Close quarters peel-back if pressed too tight (< 220u unless shotgun breacher)
	if ( flDist < 220.0f && !bBreacher )
	{
		Vector vecFall;
		bool bCr = true;
		if ( FindNavFallbackArea( pEnemy, 160.0f, 420.0f, vecFall, bCr ) )
			return BeginNavMove( vecFall, TACTIC_IRG_REPOSITION, ACT_RUN_AIM, 2.0f, 3.0f, bCr );
	}

	// Periodic angle rotation if holding same cover > 5.0s so Combine Overwatch cannot lock >2.5s flush timer
	if ( (now - m_flCoverEnterTime) > 5.0f && now >= m_flIrgNextShiftAt )
	{
		Vector vecNewCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 170.0f, 700.0f, vecNewCov, vecPeek, bCr, false, true, &vecEnemyFwd ) &&
			 vecNewCov.DistTo( m_pOwner->GetAbsOrigin() ) >= 150.0f )
		{
			m_flIrgNextShiftAt = now + RandomFloat( 3.5f, 5.5f );
			m_flCoverEnterTime = now;
			return BeginNavMove( vecNewCov, TACTIC_IRG_REPOSITION, ACT_RUN, 2.5f, 3.8f, bCr );
		}
	}

	// LKP watch window before rotating
	if ( !bSeen && now < m_flLKPWatchUntil )
	{
		m_ActivePosture = TACTIC_IRG_DIVERSION;
		m_vecFaceTarget = m_vecLastEnemyLKP + Vector( 0, 0, 48.0f );
		m_bCrouchOnArrival = true;
		return TACTIC_ACT_HOLD_LKP;
	}

	if ( bCanShoot && now >= m_flNextReactionFireAt )
	{
		m_ActivePosture = TACTIC_IRG_DIVERSION;
		g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_IRG_DIVERSION, 2.0f );
		return TACTIC_ACT_FIRE_BURST;
	}

	if ( !bCanShoot )
	{
		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 120.0f, 650.0f, vecCov, vecPeek, bCr ) )
			return BeginNavMove( vecCov, TACTIC_IRG_DIVERSION, ACT_RUN_AIM, 2.5f, 3.5f, bCr );
	}

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// DOCTRINE 6: USMC Fireteam (npc_us_soldier)
// Base-of-Fire Suppression (M249/Overwatch) paired with Bounding & Flank/Flush
//-----------------------------------------------------------------------------
TacticalAction_t CAI_TacticsController::EvaluateUsmcDoctrine( CBaseEntity *pEnemy )
{
	if ( !m_pOwner || !pEnemy )
		return TACTIC_ACT_NONE;

	const float now = gpGlobals->curtime;
	const bool bSeen = m_pOwner->HasCondition( COND_SEE_ENEMY );
	const bool bCanShoot = bSeen && m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK1 );
	const float flDist = m_pOwner->GetAbsOrigin().DistTo( pEnemy->GetAbsOrigin() );
	const Vector vecThreatEye = GetEnemyEyePos( pEnemy );
	const Vector vecEnemyFwd = GetEnemyForwardFlat( pEnemy );
	const bool bInCover = HasNavCoverAtOrigin( m_pOwner->GetAbsOrigin(), vecThreatEye );
	const bool bBreacher = (m_Role == TACTICAL_ROLE_BREACHER);
	const bool bSupport = (m_Role == TACTICAL_ROLE_SUPPORT || m_Role == TACTICAL_ROLE_OVERWATCH);

	// 1. Empty magazine -> duck/displace to nav cover cleanly to reload
	CBaseCombatWeapon *pWep = m_pOwner->GetActiveWeapon();
	if ( pWep && pWep->UsesClipsForAmmo1() && pWep->Clip1() <= 0 )
	{
		if ( bInCover )
			return TACTIC_ACT_RELOAD_COVER;

		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 100.0f, 480.0f, vecCov, vecPeek, bCr ) )
			return BeginNavMove( vecCov, TACTIC_USMC_SUPPRESSED, ACT_RUN, 2.2f, 3.2f, true );
		return TACTIC_ACT_RELOAD_COVER;
	}

	// 2. Heavy Suppression Pin / Lateral Displacement
	if ( m_flSuppression >= 65.0f )
	{
		if ( m_flRecentDamage >= 22.0f )
		{
			Vector vecNewCov, vecPeek;
			bool bCr = true;
			if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 150.0f, 580.0f, vecNewCov, vecPeek, bCr ) &&
				 vecNewCov.DistTo( m_pOwner->GetAbsOrigin() ) >= 130.0f )
			{
				m_flRecentDamage = 0.0f;
				m_iUsmcBurstsFromPos = 0;
				return BeginNavMove( vecNewCov, TACTIC_USMC_SUPPRESSED, ACT_RUN, 2.5f, 3.5f, true );
			}
		}

		if ( bInCover && now < m_flConcealUntil )
		{
			m_ActivePosture = TACTIC_USMC_SUPPRESSED;
			m_pOwner->DesireCrouch();
			return TACTIC_ACT_HIDE_CROUCH;
		}
	}

	// 3. Frag Flush if enemy has stayed occluded in cover > 2.2s
	if ( !bSeen && (now - m_flLastSeenEnemyTime) > 2.2f && now >= m_flUsmcNextGrenadeCheckAt &&
		 m_pOwner->HasCondition( COND_CAN_RANGE_ATTACK2 ) && flDist > 260.0f && flDist < 1100.0f )
	{
		m_flUsmcNextGrenadeCheckAt = now + 5.5f;
		m_ActivePosture = TACTIC_USMC_BASE_OF_FIRE;
		m_vecFaceTarget = m_vecLastEnemyLKP + Vector( 0, 0, 32.0f );
		return TACTIC_ACT_FLUSH_GRENADE;
	}

	// 4. Fireteam Element Split: Base-of-Fire Anchor vs. Bounding / Flanking Maneuver
	CAI_Squad *pSquad = m_pOwner->GetSquad();
	int nBaseOfFire = 0, nBounders = 0;
	bool bBaseOfFire = bSupport;
	if ( pSquad )
		bBaseOfFire = g_EZ2TacticsCoordinator.ShouldUsmcBeBaseOfFire( pSquad, m_pOwner, m_Role, nBaseOfFire, nBounders );

	m_bUsmcIsBaseOfFire = bBaseOfFire;

	// Base-of-Fire Element (Support M249 / Anchor Rifle): take solid nav cover and pour suppressive bursts
	if ( bBaseOfFire )
	{
		if ( bCanShoot )
		{
			m_ActivePosture = TACTIC_USMC_BASE_OF_FIRE;
			m_bCrouchOnArrival = true;
			g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, m_pOwner->GetAbsOrigin(), TACTIC_USMC_BASE_OF_FIRE, 2.5f );
			return TACTIC_ACT_FIRE_BURST;
		}

		// Reposition slightly toward a firing lane if blocked from enemy LKP
		Vector vecStep = m_pOwner->GetAbsOrigin() + SafeNormalized( pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin() ) * 180.0f;
		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( vecStep, vecThreatEye, 90.0f, 460.0f, vecCov, vecPeek, bCr, true ) )
		{
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecCov, TACTIC_USMC_BASE_OF_FIRE, ACT_RUN_AIM, 2.6f, 4.0f, true );
		}
		return TACTIC_ACT_NONE;
	}

	// Maneuver Element (Assault & Breacher Engineers):
	const bool bSquadSuppressing = pSquad ? g_EZ2TacticsCoordinator.HasUsmcBaseOfFireActive( pSquad, m_pOwner ) : false;
	const bool bTargetVulnerable = IsTargetDistractedOrVulnerable( pEnemy );

	// 5a. Aggressive close breach when target is distracted/reloading or shotgunner within 450u
	if ( (bTargetVulnerable || bBreacher) && flDist < 420.0f )
	{
		if ( bCanShoot && (flDist < 220.0f || !bBreacher) )
		{
			m_ActivePosture = TACTIC_USMC_BOUND;
			return TACTIC_ACT_FIRE_BURST;
		}
		m_ActivePosture = TACTIC_USMC_BOUND;
		m_eMoveActivity = ACT_RUN_AIM;
		return TACTIC_ACT_CHASE;
	}

	// 5b. Coordinated Flank while Base-of-Fire suppresses
	if ( bSquadSuppressing && now >= m_flUsmcNextBoundAt && flDist > 260.0f )
	{
		Vector vecFlankGoal;
		bool bCr = false;
		if ( FindNavFlankPosition( pEnemy, m_flUsmcLastFlankSide, vecFlankGoal, bCr ) )
		{
			m_flUsmcLastFlankSide = -m_flUsmcLastFlankSide;
			m_flUsmcNextBoundAt = now + RandomFloat( 3.2f, 4.6f );
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecFlankGoal, TACTIC_USMC_FLANK, ACT_RUN_AIM, 3.0f, 4.5f, bCr );
		}
	}

	// 5c. Successive Bounding Overwatch (220-280u cover-to-cover advances)
	const float flPreferredDist = bBreacher ? 220.0f : 380.0f;
	if ( flDist > flPreferredDist && now >= m_flUsmcNextBoundAt && (m_iUsmcBurstsFromPos >= 1 || !bCanShoot) )
	{
		const float flHopDist = bBreacher ? 290.0f : 230.0f;
		Vector vecAnchor = m_pOwner->GetAbsOrigin() + SafeNormalized( pEnemy->GetAbsOrigin() - m_pOwner->GetAbsOrigin() ) * flHopDist;
		Vector vecBoundGoal, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( vecAnchor, vecThreatEye, 70.0f, 260.0f, vecBoundGoal, vecPeek, bCr, true ) )
		{
			m_iUsmcBurstsFromPos = 0;
			m_flUsmcNextBoundAt = now + RandomFloat( 2.8f, 4.2f );
			m_vecFaceTarget = vecThreatEye;
			return BeginNavMove( vecBoundGoal, TACTIC_USMC_BOUND, ACT_RUN_AIM, 2.5f, 3.8f, bCr );
		}
	}

	// 5d. Close quarters peel-back for non-breacher rifles if rushed inside 170u
	if ( flDist < 170.0f && !bBreacher )
	{
		Vector vecFall;
		bool bCr = true;
		if ( FindNavFallbackArea( pEnemy, 130.0f, 360.0f, vecFall, bCr ) )
			return BeginNavMove( vecFall, TACTIC_USMC_BOUND, ACT_RUN_AIM, 2.0f, 3.0f, bCr );
	}

	// 5e. LKP Watch or Deliver Bounding Fire
	if ( !bSeen && now < m_flLKPWatchUntil )
	{
		m_ActivePosture = TACTIC_USMC_BOUND;
		m_vecFaceTarget = m_vecLastEnemyLKP + Vector( 0, 0, 48.0f );
		m_bCrouchOnArrival = true;
		return TACTIC_ACT_HOLD_LKP;
	}

	if ( bCanShoot && now >= m_flNextReactionFireAt )
	{
		m_ActivePosture = (m_ActivePosture == TACTIC_USMC_FLANK) ? TACTIC_USMC_FLANK : TACTIC_USMC_BOUND;
		g_EZ2TacticsCoordinator.ClaimPosition( m_pOwner, m_pOwner->GetAbsOrigin(), m_ActivePosture, 2.0f );
		return TACTIC_ACT_FIRE_BURST;
	}

	if ( !bInCover && !bCanShoot )
	{
		Vector vecCov, vecPeek;
		bool bCr = true;
		if ( FindTacticalNavCover( m_pOwner->GetAbsOrigin(), vecThreatEye, 100.0f, 520.0f, vecCov, vecPeek, bCr, true, false, &vecEnemyFwd ) )
			return BeginNavMove( vecCov, TACTIC_USMC_BOUND, ACT_RUN_AIM, 2.4f, 3.4f, bCr );
	}

	return TACTIC_ACT_NONE;
}

//-----------------------------------------------------------------------------
// Entry Point: Evaluate Generic Tactical Action
//-----------------------------------------------------------------------------
TacticalAction_t CAI_TacticsController::EvaluateTacticalAction()
{
	if ( !UsesCustomDoctrine() || !m_pOwner || !m_pOwner->IsAlive() )
		return TACTIC_ACT_NONE;

	if ( m_pOwner->IsInAScript() || m_pOwner->IsOnFire() || m_pOwner->GetState() != NPC_STATE_COMBAT )
		return TACTIC_ACT_NONE;

	if ( m_pOwner->HasCondition( COND_HEAR_DANGER ) )
		return TACTIC_ACT_NONE;

	CBaseEntity *pEnemy = m_pOwner->GetEnemy();
	if ( !pEnemy || !pEnemy->IsAlive() )
		return TACTIC_ACT_NONE;

	const float now = gpGlobals->curtime;
	if ( m_bMovingToGoal && now < m_flPostureHoldUntil )
		return TACTIC_ACT_NONE;

	if ( now < m_flNextEvalTime )
		return TACTIC_ACT_NONE;

	m_flNextEvalTime = now + RandomFloat( 0.25f, 0.45f );

	switch ( GetEffectiveDoctrine() )
	{
	case TACTICS_DOCTRINE_SOLDAT:
		return EvaluateSoldatDoctrine( pEnemy );
	case TACTICS_DOCTRINE_REBEL:
		return EvaluateRebelDoctrine( pEnemy );
	case TACTICS_DOCTRINE_REFUGEE:
		return EvaluateRefugeeDoctrine( pEnemy );
	case TACTICS_DOCTRINE_COMBINE_OVERWATCH:
		return EvaluateCombineOverwatchDoctrine( pEnemy );
	case TACTICS_DOCTRINE_IRG:
		return EvaluateIrgDoctrine( pEnemy );
	case TACTICS_DOCTRINE_USMC:
		return EvaluateUsmcDoctrine( pEnemy );
	default:
		return TACTIC_ACT_NONE;
	}
}

int CAI_TacticsController::SelectTacticalSchedule()
{
	TacticalAction_t act = EvaluateTacticalAction();
	switch ( act )
	{
	case TACTIC_ACT_MOVE_RUN:
	case TACTIC_ACT_MOVE_AIM:
	case TACTIC_ACT_WALK_AIM:
	case TACTIC_ACT_FALLBACK:
	case TACTIC_ACT_FLANK_STEALTH:
	case TACTIC_ACT_FADE_REPOSITION:
	case TACTIC_ACT_MELEE_AMBUSH_WAIT:
		m_pOwner->m_vecLastPosition = m_vecTacticalGoal;
		return SCHED_FORCED_GO_RUN;
	case TACTIC_ACT_HOLD_LKP:
	case TACTIC_ACT_AMBUSH_HOLD:
		return SCHED_COMBAT_FACE;
	case TACTIC_ACT_FIRE_BURST:
		return SCHED_RANGE_ATTACK1;
	case TACTIC_ACT_MELEE_STRIKE:
		return SCHED_MELEE_ATTACK1;
	case TACTIC_ACT_CHASE:
		return SCHED_CHASE_ENEMY;
	case TACTIC_ACT_ROUT:
		return SCHED_RUN_FROM_ENEMY;
	case TACTIC_ACT_RELOAD_COVER:
		return SCHED_HIDE_AND_RELOAD;
	default:
		return SCHED_NONE;
	}
}

//-----------------------------------------------------------------------------
// 3D Debug Overlays (ez2_tactics_debug / hlz_ai_debug)
//-----------------------------------------------------------------------------
void CAI_TacticsController::DrawDebugOverlays( CBaseEntity *pEnemy )
{
	if ( !m_pOwner )
		return;

	const char *pszDoc = TacticsDoctrineName( GetEffectiveDoctrine() );
	char szHeader[128];
	Q_snprintf( szHeader, sizeof( szHeader ), "[%s] P:%d S:%.0f M:%.0f%s%s%s%s%s",
		pszDoc, (int)m_ActivePosture, m_flSuppression, m_flEffectiveMorale,
		m_bArmorSupportActive ? " T72" : "",
		IsEscortingCivilian() ? " ESCORT" : "",
		m_bHighLowKneeling ? " KNEEL" : "",
		(GetEffectiveDoctrine() == TACTICS_DOCTRINE_IRG && m_bIrgAmbushReady) ? " AMBUSH" : "",
		(GetEffectiveDoctrine() == TACTICS_DOCTRINE_USMC && m_bUsmcIsBaseOfFire) ? " BOF" : "" );

	NDebugOverlay::Text( m_pOwner->EyePosition() + Vector( 0, 0, 18.0f ), szHeader, false, 0.15f );

	if ( m_bMovingToGoal )
	{
		NDebugOverlay::Line( m_pOwner->GetAbsOrigin() + Vector( 0, 0, 24.0f ), m_vecTacticalGoal + Vector( 0, 0, 24.0f ), 0, 255, 220, true, 0.15f );
		NDebugOverlay::Box( m_vecTacticalGoal, Vector( -14, -14, 0 ), Vector( 14, 14, 36 ), 0, 255, 220, 64, 0.15f );
	}

	if ( m_bArmorSupportActive && m_hSupportTank.Get() )
	{
		NDebugOverlay::Line( m_pOwner->WorldSpaceCenter(), m_hSupportTank->WorldSpaceCenter(), 255, 200, 0, true, 0.15f );
	}

	CBaseEntity *pEscortCit = NULL;
	Vector vecHaven = vec3_origin;
	if ( g_EZ2TacticsCoordinator.GetEscortAssignment( m_pOwner, &pEscortCit, &vecHaven ) && pEscortCit )
	{
		NDebugOverlay::Line( m_pOwner->WorldSpaceCenter(), pEscortCit->WorldSpaceCenter(), 100, 255, 100, true, 0.15f );
		NDebugOverlay::Line( pEscortCit->WorldSpaceCenter(), vecHaven + Vector( 0, 0, 24.0f ), 100, 255, 100, true, 0.15f );
		NDebugOverlay::Cross3D( vecHaven, 16.0f, 80, 255, 80, true, 0.15f );
	}

	if ( pEnemy && gpGlobals->curtime < m_flLKPWatchUntil )
	{
		NDebugOverlay::Cross3D( m_vecLastEnemyLKP + Vector( 0, 0, 48.0f ), 12.0f, 255, 80, 80, true, 0.15f );
	}
}
