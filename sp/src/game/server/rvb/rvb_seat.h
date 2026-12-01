//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Server-side RVB passenger seat entity (CRVBSeat) and IServerVehicle
//          implementation (CRVBServerVehicle), plus exit hull tracing,
//          WalkCabin exit placement, door lock toggle, seat switching,
//          and crew damage protection hooks.
//
//=============================================================================//
#ifndef RVB_SEAT_H
#define RVB_SEAT_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "iservervehicle.h"
#include "in_buttons.h"
#include "vehicle_base.h"
#include "rvb_shareddefs.h"

class CRVBBase;
class CRVBSeat;

//-----------------------------------------------------------------------------
// Server vehicle interface attached to each CRVBSeat
//-----------------------------------------------------------------------------
class CRVBServerVehicle : public CBaseServerVehicle
{
	DECLARE_CLASS(CRVBServerVehicle, CBaseServerVehicle);
public:
	CRVBServerVehicle();
	virtual ~CRVBServerVehicle();

	virtual bool GetPassengerExitPoint(int, Vector*, QAngle*);

	virtual void	SetVehicle(CBaseEntity* pVehicle);
	virtual void	GetVehicleViewPosition(int nRole, Vector* pOrigin, QAngle* pAngles, float* pFOV = NULL);
	virtual bool	IsPassengerEntering(void) { return false; }
	virtual bool	IsPassengerExiting(void) { return false; }
	virtual void	NPC_SetDriver(CNPC_VehicleDriver* pDriver) {}
	virtual void	NPC_DriveVehicle(void) {}

	CRVBSeat* GetSeatEntity();

	DECLARE_SIMPLE_DATADESC();
};

//-----------------------------------------------------------------------------
// Invisible child seat entity parented to a CRVBBase vehicle
//-----------------------------------------------------------------------------
class CRVBSeat : public CBaseAnimating, public IDrivableVehicle
{
	DECLARE_CLASS(CRVBSeat, CBaseAnimating);
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

public:
	CRVBSeat();
	virtual ~CRVBSeat();

	virtual void	Precache();
	virtual void	Spawn();
	virtual void	Think();
	virtual int		UpdateTransmitState() { return SetTransmitState(FL_EDICT_ALWAYS); }
	virtual int ObjectCaps();
	virtual void Use(CBaseEntity*, CBaseEntity*, USE_TYPE, float);
	virtual void	CreateServerVehicle();
	void			DestroyServerVehicle();

	void			InitSeat(CRVBBase* pParent, int seatIndex1Based, const RVBSeatSpec_t& spec, const char* seatModel, const Vector& localPos, const QAngle& localAng);

	CRVBBase* GetParentVehicle() const;
	int				GetSeatIndex() const { return m_nSeatIndex; }
	const RVBSeatSpec_t* GetSeatSpec() const;

	// IDrivableVehicle
	virtual CBaseEntity* GetDriver(void);
	virtual void		ItemPostFrame(CBasePlayer* pPlayer);
	virtual void		SetupMove(CBasePlayer* player, CUserCmd* ucmd, IMoveHelper* pHelper, CMoveData* move);
	virtual void		ProcessMovement(CBasePlayer* pPlayer, CMoveData* pMoveData) {}
	virtual void		FinishMove(CBasePlayer* player, CUserCmd* ucmd, CMoveData* move) {}
	virtual bool		CanEnterVehicle(CBaseEntity* pEntity);
	virtual bool		CanExitVehicle(CBaseEntity* pEntity);
	virtual void		SetVehicleEntryAnim(bool bOn) {}
	virtual void		SetVehicleExitAnim(bool bOn, Vector vecEyeExitEndpoint) {}
	virtual void		EnterVehicle(CBaseCombatCharacter* pPassenger);
	virtual bool		AllowBlockedExit(CBaseCombatCharacter* pPassenger, int nRole) { return true; }
	virtual bool		AllowMidairExit(CBaseCombatCharacter* pPassenger, int nRole) { return true; }
	virtual void		PreExitVehicle(CBaseCombatCharacter* pPassenger, int nRole);
	virtual void		ExitVehicle(int nRole);
	virtual string_t	GetVehicleScriptName() { return m_iszVehicleScript; }
	virtual bool		PassengerShouldReceiveDamage(CTakeDamageInfo& info) { return true; }
	virtual IServerVehicle* GetServerVehicle() { return m_pServerVehicle; }

	Vector				FindSafeExitPos(CBasePlayer* pPlayer);

	CNetworkHandle(CRVBBase, m_hParentVehicle);
	CNetworkHandle(CBasePlayer, m_hDriver);
	CNetworkVar(int, m_nSeatIndex);		// 1-based matching RVB Lua

private:
	CRVBServerVehicle* m_pServerVehicle;
	string_t			m_iszVehicleScript;
	bool				m_bAllowWeapons;
	float				m_flInitialEyeYaw;
};

// Seat & crew global helpers (called from player hooks & commands)
bool RVB_IsVehicleLockedFor(CRVBBase* pVeh, CBasePlayer* pPlayer);
void RVB_ToggleVehicleLock(CRVBBase* pVeh, CBasePlayer* pPlayer);
bool RVB_SwitchSeat(CBasePlayer* pPlayer, int targetSeat1Based);
bool RVB_ShouldBlockCrewDamage(CBasePlayer* pVictim, CTakeDamageInfo& info);
void RVB_ClampOccupantDamage(CBasePlayer* pVictim, CTakeDamageInfo& info);

#endif // RVB_SEAT_H
