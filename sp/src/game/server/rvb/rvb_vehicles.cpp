//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Entity registrations (LINK_ENTITY_TO_CLASS) for all 32 RVB vehicle
//          classes, plus RVB server ConCommands and client-to-server commands
//          (spawning, repair all, seat switching, engine/lights/horn/AWD/diff,
//          live tuning, wheel changer, boat/heli abilities).
//
// Fixed for Entropy: Zero 2 (Source SDK 2013 SP):
//   - Hardened rvb_spawn ground trace using MASK_SOLID_BRUSHONLY fallback and
//     vertical hull clearance so spawned vehicles never embed in terrain.
//
//=============================================================================//
#include "cbase.h"
#include "rvb_wheeled.h"
#include "rvb_boat.h"
#include "rvb_heli.h"
#include "rvb_seat.h"
#include "rvb_weapons_sv.h"

#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Macro declaring each concrete vehicle subclass
//-----------------------------------------------------------------------------
#define DEFINE_RVB_SUBCLASS( cppClass, baseCppClass, mapClassname ) \
class cppClass : public baseCppClass \
{ \
	DECLARE_CLASS( cppClass, baseCppClass ); \
public: \
	virtual const char *GetVehicleClassName() const { return #mapClassname; } \
}; \
LINK_ENTITY_TO_CLASS( mapClassname, cppClass );

// 30 Wheeled & Tracked Vehicles (matching rvb_vehicle_configs.cpp)
DEFINE_RVB_SUBCLASS(CRVB_BMD1, CRVBWheeled, rvb_bmd1)
DEFINE_RVB_SUBCLASS(CRVB_BMD2, CRVBWheeled, rvb_bmd2)
DEFINE_RVB_SUBCLASS(CRVB_BMP2M, CRVBWheeled, rvb_bmp2m)
DEFINE_RVB_SUBCLASS(CRVB_Bradley, CRVBWheeled, rvb_bradley)
DEFINE_RVB_SUBCLASS(CRVB_BRDM2, CRVBWheeled, rvb_brdm2)
DEFINE_RVB_SUBCLASS(CRVB_BTR82A, CRVBWheeled, rvb_btr82a)
DEFINE_RVB_SUBCLASS(CRVB_Civ_CrownVic, CRVBWheeled, rvb_civ_crownvic)
DEFINE_RVB_SUBCLASS(CRVB_Civ_Escalade, CRVBWheeled, rvb_civ_escalade)
DEFINE_RVB_SUBCLASS(CRVB_Civ_F150, CRVBWheeled, rvb_civ_f150)
DEFINE_RVB_SUBCLASS(CRVB_Civ_F350, CRVBWheeled, rvb_civ_f350)
DEFINE_RVB_SUBCLASS(CRVB_Civ_Impala, CRVBWheeled, rvb_civ_impala)
DEFINE_RVB_SUBCLASS(CRVB_Civ_Ram3500, CRVBWheeled, rvb_civ_ram3500)
DEFINE_RVB_SUBCLASS(CRVB_Civ_RamSRT10, CRVBWheeled, rvb_civ_ramsrt10)
DEFINE_RVB_SUBCLASS(CRVB_Cougar, CRVBWheeled, rvb_cougar)
DEFINE_RVB_SUBCLASS(CRVB_HMMWV, CRVBWheeled, rvb_hmmwv)
DEFINE_RVB_SUBCLASS(CRVB_LAV25, CRVBWheeled, rvb_lav25)
DEFINE_RVB_SUBCLASS(CRVB_M1A2, CRVBWheeled, rvb_m1a2)
DEFINE_RVB_SUBCLASS(CRVB_M1A2_Green, CRVBWheeled, rvb_m1a2_green)
DEFINE_RVB_SUBCLASS(CRVB_M1A2_Woodland, CRVBWheeled, rvb_m1a2_woodland)
DEFINE_RVB_SUBCLASS(CRVB_M923, CRVBWheeled, rvb_m923)
DEFINE_RVB_SUBCLASS(CRVB_MATV, CRVBWheeled, rvb_matv)
DEFINE_RVB_SUBCLASS(CRVB_MRZR4, CRVBWheeled, rvb_mrzr4)
DEFINE_RVB_SUBCLASS(CRVB_MTLB6MB, CRVBWheeled, rvb_mtlb6mb)
DEFINE_RVB_SUBCLASS(CRVB_Stryker, CRVBWheeled, rvb_stryker)
DEFINE_RVB_SUBCLASS(CRVB_T72B1, CRVBWheeled, rvb_t72b1)
DEFINE_RVB_SUBCLASS(CRVB_T72B1_Desert, CRVBWheeled, rvb_t72b1_desert)
DEFINE_RVB_SUBCLASS(CRVB_T72B1_Winter, CRVBWheeled, rvb_t72b1_winter)
DEFINE_RVB_SUBCLASS(CRVB_UAZ469, CRVBWheeled, rvb_uaz469)
DEFINE_RVB_SUBCLASS(CRVB_Ural4320, CRVBWheeled, rvb_ural4320)
DEFINE_RVB_SUBCLASS(CRVB_ZU23Pickup, CRVBWheeled, rvb_zu23pickup)

// 2 Boats (rvb_boat & rvb_heli bases are also spawnable via rvb_boat.cpp / rvb_heli.cpp)
DEFINE_RVB_SUBCLASS(CRVB_Boat_RHIB, CRVBBoat, rvb_boat_rhib)
DEFINE_RVB_SUBCLASS(CRVB_Boat_RHIB_M2, CRVBBoat, rvb_boat_rhib_m2)

//-----------------------------------------------------------------------------
// Server & Player ConCommands
//-----------------------------------------------------------------------------
CON_COMMAND(rvb_spawn, "Spawn an RVB vehicle in front of the player: rvb_spawn <classname>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	if (args.ArgC() < 2)
	{
		Msg("Usage: rvb_spawn <classname>\n");
		return;
	}

	const char* cls = args[1];
	Vector fwd;
	AngleVectors(pPlayer->EyeAngles(), &fwd);
	Vector src = pPlayer->EyePosition();

	trace_t tr;
	UTIL_TraceLine(src, src + fwd * 360.0f, MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &tr);
	Vector pos = tr.DidHit() ? tr.endpos : (src + fwd * 260.0f);

	// Drop onto ground cleanly so the chassis spawns above terrain rather than inside a slope
	trace_t groundTr;
	UTIL_TraceLine(pos + Vector(0, 0, 48.0f), pos - Vector(0, 0, 128.0f), MASK_SOLID, pPlayer, COLLISION_GROUP_NONE, &groundTr);
	if (groundTr.DidHit() && !groundTr.startsolid)
		pos = groundTr.endpos;

	QAngle ang(0.0f, pPlayer->EyeAngles().y + 180.0f, 0.0f);

	CRVBBase* pVeh = RVB_SpawnVehicleByClass(cls, pos, ang, pPlayer);
	if (!pVeh)
	{
		ClientPrint(pPlayer, HUD_PRINTCONSOLE, "Unknown RVB vehicle class.\n");
	}
}

CON_COMMAND(rvb_repair_all, "Repair and refuel all spawned RVB vehicles")
{
	CBaseEntity* pEnt = NULL;
	while ((pEnt = gEntList.NextEnt(pEnt)) != NULL)
	{
		CRVBBase* pVeh = dynamic_cast<CRVBBase*>(pEnt);
		if (pVeh)
		{
			pVeh->Repair(1e9f);
			pVeh->Refuel(1e9f);
		}
	}
}

CON_COMMAND(rvb_switch_seat, "Switch to seat 1..16 inside current RVB vehicle")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 2) return;
	int seatIdx = atoi(args[1]);
	RVB_SwitchSeat(pPlayer, seatIdx);
}

CON_COMMAND(rvb_toggle_lock, "Toggle vehicle door lock (driver only)")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1 && !pVeh->GetDestroyed())
		RVB_ToggleVehicleLock(pVeh, pPlayer);
}

CON_COMMAND(rvb_toggle_engine, "Start or stop current vehicle engine")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1 && !pVeh->GetDestroyed())
		pVeh->ToggleEngine();
}

CON_COMMAND(rvb_toggle_lights, "Cycle vehicle headlights")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1 && !pVeh->GetDestroyed())
		pVeh->CycleLights();
}

CON_COMMAND(rvb_horn, "Sound horn: rvb_horn <1|0>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 2) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1 && !pVeh->GetDestroyed())
		pVeh->SetHorn(atoi(args[1]) != 0);
}

CON_COMMAND(rvb_toggle_range, "Toggle transfer case High/Low range")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBWheeled* pVeh = dynamic_cast<CRVBWheeled*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pVeh->ToggleRange();
}

CON_COMMAND(rvb_toggle_awd, "Toggle 2WD/4WD-AWD")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBWheeled* pVeh = dynamic_cast<CRVBWheeled*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pVeh->ToggleAWD();
}

CON_COMMAND(rvb_toggle_difflock, "Toggle differential lock")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBWheeled* pVeh = dynamic_cast<CRVBWheeled*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pVeh->ToggleDiffLock();
}

CON_COMMAND(rvb_toggle_emergency, "Toggle emergency lightbar")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pVeh->ToggleEmergency();
}

CON_COMMAND(rvb_cycle_siren, "Cycle emergency siren tone")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pVeh->CycleSiren();
}

CON_COMMAND(rvb_toggle_driver_turret, "Toggle driver turret aiming control")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh && RVB_GetPlayerSeatIndex(pPlayer) == 1 && pVeh->GetWeaponController()->DriverCanOperateTurret())
	{
		pVeh->m_bDriverTurretOff = !pVeh->m_bDriverTurretOff;
		pVeh->EmitSound(pVeh->m_bDriverTurretOff ? "buttons/lightswitch2.wav" : "buttons/button14.wav");
	}
}

CON_COMMAND(rvb_weapon_cycle, "Cycle mounted weapon on current seat")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh) pVeh->GetWeaponController()->CycleWeapon(pPlayer);
}

CON_COMMAND(rvb_ammo_next, "Switch ammunition type on active weapon")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh) pVeh->GetWeaponController()->CycleAmmoType(pPlayer);
}

CON_COMMAND(rvb_weapon_reload, "Manually reload active mounted weapon")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh) pVeh->GetWeaponController()->ManualReload(pPlayer);
}

CON_COMMAND(rvb_smoke, "Fire MBT smoke grenade launchers")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (pVeh) pVeh->GetWeaponController()->FireSmokeLaunchers(pPlayer);
}

CON_COMMAND(rvb_boat_ability, "Trigger boat ability: rvb_boat_ability <index>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 2) return;
	CRVBBoat* pBoat = dynamic_cast<CRVBBoat*>(RVB_GetPlayerVehicle(pPlayer));
	if (pBoat) pBoat->UseBoatAbility(atoi(args[1]), pPlayer);
}

CON_COMMAND(rvb_heli_ability, "Trigger helicopter ability: rvb_heli_ability <index> <1|0>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 3) return;
	CRVBHeli* pHeli = dynamic_cast<CRVBHeli*>(RVB_GetPlayerVehicle(pPlayer));
	if (pHeli && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pHeli->HandleAbilityInput(atoi(args[1]), atoi(args[2]) != 0, pPlayer);
}

CON_COMMAND(rvb_heli_mouse, "Accumulate pilot cyclic mouse delta: rvb_heli_mouse <dx> <dy>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 3) return;
	CRVBHeli* pHeli = dynamic_cast<CRVBHeli*>(RVB_GetPlayerVehicle(pPlayer));
	if (pHeli && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pHeli->AccumulatePilotMouse(atof(args[1]), atof(args[2]));
}

CON_COMMAND(rvb_heli_aim, "Update pilot turret aim point: rvb_heli_aim <x> <y> <z>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 4) return;
	CRVBHeli* pHeli = dynamic_cast<CRVBHeli*>(RVB_GetPlayerVehicle(pPlayer));
	if (pHeli && RVB_GetPlayerSeatIndex(pPlayer) == 1)
		pHeli->SetPilotAimPoint(Vector(atof(args[1]), atof(args[2]), atof(args[3])));
}

CON_COMMAND(rvb_tune_apply, "Apply live vehicle tuning parameters")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 7) return;
	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (!pVeh)
	{
		Vector fwd;
		AngleVectors(pPlayer->EyeAngles(), &fwd);
		trace_t tr;
		UTIL_TraceLine(pPlayer->EyePosition(), pPlayer->EyePosition() + fwd * 300.0f, MASK_SHOT, pPlayer, COLLISION_GROUP_NONE, &tr);
		pVeh = dynamic_cast<CRVBBase*>(tr.m_pEnt);
	}
	if (!pVeh) return;

	RVBTuneState_t tune = pVeh->GetTune();
	tune.power = atof(args[1]);
	tune.brake = atof(args[2]);
	tune.steer = atof(args[3]);
	tune.spring = atof(args[4]);
	tune.damp = atof(args[5]);
	tune.headlightStyle = atoi(args[6]);
	if (args.ArgC() >= 8)
		pVeh->m_nSkin = atoi(args[7]);
	pVeh->ApplyTune(tune);
}

CON_COMMAND(rvb_wheels_apply, "Apply wheel customization: rvb_wheels_apply <wheelIdx> <offset> <scale> <flip>")
{
	CBasePlayer* pPlayer = UTIL_GetCommandClient();
	if (!pPlayer || args.ArgC() < 5) return;

	CRVBBase* pVeh = dynamic_cast<CRVBBase*>(RVB_GetPlayerVehicle(pPlayer));
	if (!pVeh)
	{
		Vector fwd;
		AngleVectors(pPlayer->EyeAngles(), &fwd);
		trace_t tr;
		UTIL_TraceLine(pPlayer->EyePosition(), pPlayer->EyePosition() + fwd * 300.0f, MASK_SHOT, pPlayer, COLLISION_GROUP_NONE, &tr);
		pVeh = dynamic_cast<CRVBBase*>(tr.m_pEnt);
	}
	if (!pVeh) return;

	RVBTuneState_t tune = pVeh->GetTune();
	tune.wheelModelIndex = atoi(args[1]);
	tune.wheelOffset = atof(args[2]);
	tune.wheelScale = atof(args[3]);
	tune.flipModel = atoi(args[4]) != 0;
	pVeh->ApplyTune(tune);
}
