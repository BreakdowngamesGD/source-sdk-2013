//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Garry's Mod-style Physics Gun (shared header)
//
//=============================================================================//

#ifndef WEAPON_PHYSGUN_H
#define WEAPON_PHYSGUN_H
#ifdef _WIN32
#pragma once
#endif

#ifdef CLIENT_DLL

class C_BasePlayer;

// Helper used by CInput::CreateMove / ExtraMouseSample in in_main.cpp
// to lock camera view angles while rotating a held object with IN_USE.
bool Physgun_IsHoldingObject( C_BasePlayer *pPlayer );

#else // SERVER

#include "basecombatweapon.h"

class CGravControllerPoint : public IMotionEvent
{
	DECLARE_SIMPLE_DATADESC();

public:
	CGravControllerPoint( void );
	~CGravControllerPoint( void );

	void AttachEntity( CBaseEntity *pEntity, IPhysicsObject *pPhys, const Vector &position );
	void DetachEntity( bool bWakeObject = true );

	void SetMaxVelocity( float maxVel )
	{
		m_maxVel = maxVel;
	}

	void SetTargetPosition( const Vector &target )
	{
		m_targetPosition = target;
		if ( m_attachedEntity == NULL )
		{
			m_worldPosition = target;
		}
		m_timeToArrive = gpGlobals->frametime;
	}

	void SetTargetRotation( const QAngle &angles )
	{
		m_targetRotation = angles;
	}

	const QAngle &GetTargetRotation( void ) const
	{
		return m_targetRotation;
	}

	bool IsAttached( void ) const
	{
		return ( m_controller != NULL );
	}

	virtual IMotionEvent::simresult_e Simulate( IPhysicsMotionController *pController, IPhysicsObject *pObject, float deltaTime, Vector &linear, AngularImpulse &angular );

	Vector			m_localPosition;
	Vector			m_targetPosition;
	Vector			m_worldPosition;
	float			m_saveDamping;
	float			m_saveRotDamping;
	float			m_maxVel;
	float			m_maxAcceleration;
	Vector			m_maxAngularAcceleration;
	EHANDLE			m_attachedEntity;
	QAngle			m_targetRotation;
	float			m_timeToArrive;

	IPhysicsMotionController *m_controller;
};

class CWeaponPhysGun : public CBaseCombatWeapon
{
	DECLARE_DATADESC();

public:
	DECLARE_CLASS( CWeaponPhysGun, CBaseCombatWeapon );
	DECLARE_SERVERCLASS();

	CWeaponPhysGun();

	virtual void	Spawn( void );
	virtual void	OnRestore( void );
	virtual void	Precache( void );
	virtual void	UpdateOnRemove( void );

	virtual void	PrimaryAttack( void );
	virtual void	SecondaryAttack( void );
	virtual void	WeaponIdle( void );
	virtual void	ItemPostFrame( void );
	virtual bool	Holster( CBaseCombatWeapon *pSwitchingTo = NULL );
	virtual void	Drop( const Vector &vecVelocity );
	virtual bool	Reload( void );
	virtual bool	HasAnyAmmo( void );

	virtual int ObjectCaps( void )
	{
		int caps = BaseClass::ObjectCaps();
		if ( m_bActive )
		{
			caps |= FCAP_DIRECTIONAL_USE;
		}
		return caps;
	}

private:
	void	AttachObject( CBaseEntity *pObject, const Vector &start, const Vector &end, float distance );
	void	DetachObject( bool bWakeObject = true );
	void	FreezeObject( void );
	void	UnfreezeEntity( CBaseEntity *pObject );
	void	UnfreezeAllObjects( void );
	void	RotateObject( CBasePlayer *pOwner, const CUserCmd *pCmd );

	void	EffectCreate( void );
	void	EffectUpdate( void );
	void	EffectDestroy( void );

	void	SoundCreate( void );
	void	SoundDestroy( void );
	void	SoundStop( void );
	void	SoundStart( void );
	void	SoundUpdate( void );

private:
	CNetworkVar( bool, m_bActive );
	CNetworkHandle( CBaseEntity, m_hObject );
	CNetworkVector( m_vecLocalHitPos );
	CNetworkVar( int, m_viewModelIndex );

	float		m_distance;
	float		m_movementLength;
	float		m_lastYaw;
	int			m_soundState;
	Vector		m_originalObjectPosition;

	bool		m_bWaitForAttackRelease;
	bool		m_bRotating;
	bool		m_bWasSnapping;
	QAngle		m_angLockedEyeAngles;
	QAngle		m_angUnsnappedRotation;
	float		m_flLastReloadPressTime;

	CGravControllerPoint		m_gravCallback;
	CUtlVector< EHANDLE >		m_FrozenObjects;
};

#endif // CLIENT_DLL

#endif // WEAPON_PHYSGUN_H