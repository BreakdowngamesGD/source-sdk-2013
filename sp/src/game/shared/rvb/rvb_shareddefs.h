//========= Copyright Realistic Vehicle Base Port, All rights reserved. ============//
//
// Purpose: Shared constants, enums, data structures, ConVars, and math helpers
//          for Realistic Vehicle Base (RVB) in Source SDK 2013 (mod_ez2).
//
// Companion Verification Notes:
//   - All RVB axle travel, tire stiffness, CG inertia, and wheel radius fields
//     (after the rvb_vehicle_configs.cpp fix) are in SI (meters, kg, N, N/m).
//   - Wheel positions (`wheels[i].pos`) and model bounds remain in Source inches.
//
//=============================================================================//
#ifndef RVB_SHAREDDEFS_H
#define RVB_SHAREDDEFS_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "mathlib/vector.h"
#include "utlvector.h"
#include "utlmap.h"

//-----------------------------------------------------------------------------
// Unit conversions (Source engine inches <-> SI meters)
//-----------------------------------------------------------------------------
#ifndef RVB_UNIT
// 1 Source inch = 0.0254 meters (exact international inch; matches 1 / 39.3700787f)
#define RVB_UNIT		0.0254f
#endif

#ifndef RVB_M2U
// 1 meter = 39.3700787 Source inches
// Note: 0.4064 m * 39.3700787 = 16.0 inches; 0.1778 m * 39.3700787 = 7.0 inches
#define RVB_M2U			39.3700787f
#endif

#ifndef RVB_GRAVITY
// Real-world gravitational acceleration (m/s^2).
// HL2 / EZ2 defaults sv_gravity to 600 in/s^2 (15.24 m/s^2), which is 1.55x Earth
// gravity; rvb_gravity 1 clamps vehicle gravity to 9.81 m/s^2.
#define RVB_GRAVITY		9.81f
#endif

#define RVB_MPH_TO_MS	0.44704f
#define RVB_KMH_TO_MS	(1.0f / 3.6f)
#define RVB_MS_TO_KMH	3.6f
#define RVB_MS_TO_MPH	2.23693629f
#define RVB_MS_TO_KNOTS	1.94384449f

#define RVB_MAX_SEATS			16
#define RVB_MAX_WHEELS			16
#define RVB_MAX_AXLES			8
#define RVB_MAX_TRACKS			2
#define RVB_MAX_TRACK_SPIN		8
#define RVB_MAX_WEAPONS			8
#define RVB_MAX_AMMO_TYPES		4
#define RVB_MAX_BARRELS			8
#define RVB_MAX_LIGHTS			24
#define RVB_MAX_EMERG_LIGHTS	24
#define RVB_MAX_EMERG_SIRENS	6
#define RVB_MAX_COMPONENTS		8
#define RVB_MAX_TORQUE_PTS		16
#define RVB_MAX_RANGES			4
#define RVB_MAX_GEARS			10
#define RVB_MAX_SKINS			12
#define RVB_MAX_BOAT_FLOATS		12
#define RVB_MAX_HELI_ABILITIES	10
#define RVB_MAX_GLASS_HITS		48

// Sanity check on bitfields in DT_RVBWheeled:
// m_nWheelOffBits and m_nWheelBlownBits are transmitted as 16-bit unsigned ints,
// so RVB_MAX_WHEELS should be <= 16 (or widen those SendPropInt/RecvPropInt to 32 bits).
static_assert(RVB_MAX_WHEELS <= 16, "Widen m_nWheelOffBits / m_nWheelBlownBits to 32 bits if RVB_MAX_WHEELS > 16");

//-----------------------------------------------------------------------------
// Shared Vehicle Kinds & Enums
//-----------------------------------------------------------------------------
enum RVBVehicleKind_t
{
	RVB_VEH_BASE = 0,
	RVB_VEH_WHEELED,
	RVB_VEH_BOAT,
	RVB_VEH_HELI,
};

enum RVBTransType_t
{
	RVB_TRANS_AUTO = 0,
	RVB_TRANS_MANUAL,
	RVB_TRANS_CVT,
};

enum RVBLightType_t
{
	RVB_LIGHT_HEAD = 0,
	RVB_LIGHT_TAIL,
	RVB_LIGHT_BRAKE,
	RVB_LIGHT_REVERSE,
	RVB_LIGHT_NAV,
	RVB_LIGHT_BEACON,
	RVB_LIGHT_STROBE,
};

enum RVBWeaponKind_t
{
	RVB_WPN_GUN = 0,
	RVB_WPN_MISSILE,
};

enum RVBAmmoRackKind_t
{
	RVB_AMMORACK_NONE = 0,
	RVB_AMMORACK_BLOWOUT,
	RVB_AMMORACK_CAROUSEL,
};

enum RVBEngineClass_t
{
	RVB_ENG_PETROL = 0,
	RVB_ENG_HEAVY_DIESEL,
	RVB_ENG_SPORT,
};

enum RVBComponentType_t
{
	RVB_COMP_ENGINE = 0,
	RVB_COMP_RADIATOR,
	RVB_COMP_FUELTANK,
	RVB_COMP_TRANSMISSION,
	RVB_COMP_STEERING,
	RVB_COMP_ROTOR_MAIN,
	RVB_COMP_ROTOR_TAIL,
	RVB_COMP_COUNT,
};

enum RVBEmergencyPattern_t
{
	RVB_EMERG_SINGLE = 0,
	RVB_EMERG_DOUBLE,
	RVB_EMERG_ALTERNATING,
};

enum RVBHeliAbilityKind_t
{
	RVB_HABILITY_NONE = 0,
	RVB_HABILITY_GUN,
	RVB_HABILITY_ROCKETS,
	RVB_HABILITY_TURRET,
	RVB_HABILITY_FLARES,
	RVB_HABILITY_LIGHTS,
	RVB_HABILITY_SPOTLIGHT,
	RVB_HABILITY_RAMP,
	RVB_HABILITY_GEAR,
	RVB_HABILITY_BOAT_LIGHTS,
	RVB_HABILITY_BOAT_SEARCHLIGHT,
};

//-----------------------------------------------------------------------------
// Seat Aim View Limits
//-----------------------------------------------------------------------------
struct RVBViewLimit_t
{
	bool enabled;
	float yaw;
	float up;
	float down;
};

struct RVBSeatSpec_t
{
	const char* attachment;
	const char* view;
	float yaw;
	bool hide;
	bool sightView;				// default true; false keeps eye in seat when aiming remote/pintle weapon
	bool weapons;				// default true; false disables personal weapons even if PassengerWeapons is true
	Vector offset;
	bool hasPosOverride;
	Vector posOverride;
	RVBViewLimit_t viewLimit;
	bool hasExit;
	Vector exitPos;
	const char* anim;
};

//-----------------------------------------------------------------------------
// Engine, Transmission, Axles, Wheels, Tracks, Tires, Steering
//-----------------------------------------------------------------------------
struct RVBTorquePoint_t
{
	float rpm;
	float torqueNm;
};

struct RVBEngineSpec_t
{
	float idleRPM;
	float redlineRPM;
	float limiterRPM;
	float stallRPM;
	float inertia;
	float frictionBase;
	float frictionRPM;
	float starterTorque;
	RVBTorquePoint_t torque[RVB_MAX_TORQUE_PTS];
	int numTorquePts;
	// CVT optional direct-drive override
	bool isTurbine;
};

struct RVBTorqueConverterSpec_t
{
	bool enabled;
	float stallRatio;
	float stallRPM;
	float lockup;
	int lockupGear;
	float shiftTorque;
};

struct RVBTransRange_t
{
	const char* name;
	float ratio;
};

struct RVBCVTConfig_t
{
	bool enabled;
	float minRatio;
	float maxRatio;
	float targetRPM;
	float stallRatio;
};

struct RVBTransSpec_t
{
	RVBTransType_t type;
	float gears[RVB_MAX_GEARS];
	int numGears;
	float reverse;
	float finalRatio;
	float shiftTime;
	float clutchTorque;
	float engageRPM;
	RVBTorqueConverterSpec_t torqueConverter;
	RVBCVTConfig_t cvt;
	RVBTransRange_t ranges[RVB_MAX_RANGES];
	int numRanges;
	int defaultRange;
};

struct RVBWheelSpec_t
{
	Vector pos;				// Model-space inches
	int axle;				// 1-indexed matching Lua, converted cleanly in code
	const char* bone;
	const char* suspBone;
	float radiusOverride;	// >0 overrides ENT.WheelRadius
	float widthOverride;	// >0 overrides ENT.WheelWidth
};

struct RVBAxleSpec_t
{
	float steer;
	float springHz;
	float dampBump;
	float dampRebound;
	float travelUp;
	float travelDown;
	float arb;
	float brake;
	float handbrake;
	bool drive;
	float driveShare;
	float diffLock;
	bool awdToggle;
	bool lockToggle;
	float rollCenter;
};

struct RVBTrackSpin_t
{
	const char* bone;
	float radius;
};

struct RVBTrackSpec_t
{
	int wheels[RVB_MAX_WHEELS];		// 1-based indices into ENT.Wheels
	int numWheels;
	RVBTrackSpin_t spin[RVB_MAX_TRACK_SPIN];
	int numSpin;
};

struct RVBTrackSteerSpec_t
{
	bool enabled;
	float torque;
	float pivotSpeed;
	float ratio;
};

struct RVBSteeringSpec_t
{
	float maxAngle;
	float rate;
	float returnRate;
	float ackermann;
	float assistSlip;
	float counterGain;
};

struct RVBAeroSpec_t
{
	float CdA;
	float ClA;
	float downforceRatio;
};

struct RVBTireConfig_t
{
	float mu;
	float nominalLoad;
	float loadSens;
	float peakSlip;
	float peakAngleRad;
	float shape;
	float latMul;
	float hardMul;
	float looseMul;
	float rrMul;
};

//-----------------------------------------------------------------------------
// Weapons & Protection Specs
//-----------------------------------------------------------------------------
struct RVBExplosiveSpec_t
{
	bool enabled;
	float damage;
	float radius;
};

struct RVBMissileSpec_t
{
	float speed;
	float turnRate;
	float life;
	float damage;
	float splash;
	float radius;
};

struct RVBAmmoSpec_t
{
	const char* name;
	float damage;
	float penetration;
	RVBExplosiveSpec_t explosive;
	int belt;
	int belts;
	const char* tracerName;
	int tracer;
	float spread;
	float force;
	float speed;
	float recoil;
	bool heat;
	const char* impact;		// "apfsds", "heat", "he"
	float punch;			// N*s momentum impulse
	float fxScale;
	int heavyOverride;		// -1 inherit, 0 false, 1 true
};

struct RVBBarrelSpec_t
{
	Vector muzzle;
	const char* attachment;
	bool hasPivot;
	Vector pivot;
};

struct RVBWeaponSpec_t
{
	int seats[RVB_MAX_SEATS];	// 1-based seat priority list
	int numSeats;
	int mount;					// 1-based mount weapon index if co-axial/linked
	int on;						// 1-based parent turret weapon index if riding on another turret
	float restYaw;				// rest yaw offset (e.g., +90 / -90 for side door guns)
	const char* name;
	RVBWeaponKind_t kind;

	const char* yawBone;
	const char* pitchBone;
	const char* extraPitchBones[4];
	int numExtraPitchBones;
	Vector yawPivot;
	Vector pitchPivot;
	bool hasYawPivot;
	bool hasPitchPivot;

	Vector muzzle;
	const char* muzzleAttachment;
	Vector eye;
	bool hasEye;
	const char* eyeAttachment;

	RVBBarrelSpec_t barrels[RVB_MAX_BARRELS];
	int numBarrels;

	float yawMin, yawMax;
	bool hasYawClamp;
	float pitchMin, pitchMax;
	float traverseSpeed;
	float elevationSpeed;
	bool stabilized;
	bool thermal;

	float rpm;
	float damage;
	float penetration;
	RVBExplosiveSpec_t explosive;
	bool heavy;
	bool cannon;
	float spread;
	float force;
	float recoil;
	float punch;
	const char* impact;
	int tracer;
	const char* tracerName;

	int belt;
	int belts;
	float reloadTime;
	int loaderSeat;
	float reloadTimeNoLoader;
	float ammoSwitchTime;
	RVBAmmoSpec_t ammo[RVB_MAX_AMMO_TYPES];
	int numAmmo;

	const char* sound;
	const char* sounds[20];
	int numSounds;
	int soundLevel;
	float soundPitchMin;
	float soundPitchMax;
	float soundVol;
	const char* traverseSound;

	const char* shell;
	float flashScale;
	float fxScale;
	float fov;
	float zoomFov;
	float offsetZ;

	// Missile / ATGM constraints
	Vector launch;
	bool hasLaunch;
	float requireStopped;		// m/s threshold (0 = none)
	bool oneInFlight;
	RVBMissileSpec_t missile;
	bool noHudLead;
};

struct RVBArmorSpec_t
{
	float front;
	float side;
	float rear;
	float top;
	float bottom;
};

struct RVBERASpec_t
{
	bool enabled;
	int front;
	int side;
	int top;
	float reduce;
};

struct RVBAmmoRackSpec_t
{
	RVBAmmoRackKind_t kind;
	Vector pos;
	bool onTurret;
	float radius;
	float cookChance;
	const char* vents[4];
	int numVents;
};

struct RVBSmokeLauncherSpec_t
{
	bool enabled;
	int perSide;
	int salvos;
	float spread;
	float range;
	float duration;
	float reloadTime;
	int seats[RVB_MAX_SEATS];
	int numSeats;
	const char* attachments[8];
	int numAttachments;
};

struct RVBATFaceResist_t
{
	bool enabled;
	float front;
	float side;
	float rear;
	float top;
	float bottom;
};

struct RVBComponentSpec_t
{
	RVBComponentType_t type;
	bool enabled;
	const char* attachment;
	Vector pos;
	float radius;
	float health;
};

//-----------------------------------------------------------------------------
// Lights, Emergency, Sounds, Skins
//-----------------------------------------------------------------------------
struct RVBLightSpec_t
{
	const char* attachment;
	Vector pos;
	RVBLightType_t type;
	Color color;
	float size;
};

struct RVBEmergencyLightSpec_t
{
	const char* attachment;
	Vector pos;
	int group;
	const char* colorName;		// "red", "blue", "white", "amber"
	float size;
};

struct RVBEmergencySiren_t
{
	const char* name;
	const char* sound;
};

struct RVBEmergencySpec_t
{
	bool enabled;
	RVBEmergencyPattern_t pattern;
	float rate;
	const char* horn;
	RVBEmergencySiren_t sirens[RVB_MAX_EMERG_SIRENS];
	int numSirens;
	RVBEmergencyLightSpec_t lights[RVB_MAX_EMERG_LIGHTS];
	int numLights;
};

struct RVBEngineSoundLayer_t
{
	const char* sound;
	float rpm;
	float fadeInStart, fadeInEnd;
	float fadeOutStart, fadeOutEnd;
	float vol;
	float throttleVol;
};

struct RVBSoundsSpec_t
{
	const char* start;
	const char* stop;
	const char* horn;
	int level;
	RVBEngineSoundLayer_t engine[4];
	int numEngineLayers;
	const char* skid;
	const char* skidLoose;
};

struct RVBSkinSpec_t
{
	const char* name;
	int skin;
};

struct RVBTurretBodygroup_t
{
	const char* name;
	int val;
};

//-----------------------------------------------------------------------------
// Boat & Helicopter Extensions
//-----------------------------------------------------------------------------
struct RVBAttachPoint_t
{
	const char* name;
	Vector pos;
	QAngle ang;
};

struct RVBBoatFloat_t
{
	Vector pos;
	float w;
};

struct RVBBoatLight_t
{
	bool enabled;
	Vector pos;
	int seat;
	float pitch;
	float yaw;
	float fov;
	float farDist;
	float brightness;
	float rate;
	float yawLimit;
	float pitchMin;
	float pitchMax;
};

struct RVBBoatSpec_t
{
	bool enabled;
	RVBBoatFloat_t floats[RVB_MAX_BOAT_FLOATS];
	int numFloats;
	float draft;
	float maxDepth;
	float damping;
	float thrust;
	float reverse;
	float maxSpeed;
	Vector propPos;
	float maxSteer;
	float steerAtSpeed;
	float steerRate;
	float lateral;
	float rudder;
	float planeLift;
	float planeSpeed;
	float bank;
	float angDampRoll;
	float angDampPitch;
	float angDampYaw;
	float waves;
	float throttleRate;
	float wheelTurn;
	float fxBowX;
	float fxBowY;
	float fxSternX;

	RVBBoatLight_t frontLight;
	RVBBoatLight_t searchLight;

	const char* waterIdleSound;
	const char* waterSlowSound;
	const char* waterFastSound;
	const char* waterSlapSounds[4];
	int numWaterSlapSounds;
	const char* abilities[4];
	int numAbilities;
};

struct RVBHeliAbilitySpec_t
{
	RVBHeliAbilityKind_t kind;
	const char* name;
	int seat;
};

struct RVBFlareDispenser_t
{
	Vector pos;
	Vector dir;
};

struct RVBHeliFlares_t
{
	int count;
	int salvo;
	float interval;
	float cooldown;
	RVBFlareDispenser_t dispensers[4];
	int numDispensers;
	float speed;
	float life;
};

struct RVBNavLightSpec_t
{
	Vector pos;
	Color color;
	const char* kind; // "steady", "beacon", "strobe"
};

struct RVBHeliSpotlight_t
{
	bool enabled;
	Vector pos;
	float pitch;
	float yaw;
	float fov;
	float farDist;
	float brightness;
};

struct RVBHeliSoundLayer_t
{
	const char* sound;
	float fadeInA, fadeInB;
	float fadeOutA, fadeOutB;
	float vol;
};

struct RVBHeliSpec_t
{
	bool enabled;
	float maxThrust;
	float collectiveRate;
	float collectiveReturn;
	float thrustLag;
	float rotorRPM;
	float tailRPM;
	float spoolUp;
	float spoolDown;
	float rotorRadius;
	float tailRadius;
	Vector rateCommand;		// pitch, roll, yaw (deg/s)
	Vector rateResponse;	// pitch, roll, yaw (time constant s)
	float stickDecay;
	float cdaX;
	float cdaY;
	float cdaDisc;
	float maxSpeed;
	float etl;
	float groundEffect;
	float weathervane;
	float turnCoord;
	float yawAtSpeed;
	float vrs;

	RVBHeliFlares_t flares;
	RVBNavLightSpec_t navLights[8];
	int numNavLights;
	RVBHeliSpotlight_t spotlight;

	RVBHeliSoundLayer_t extSounds[6];
	int numExtSounds;
	RVBHeliSoundLayer_t intSounds[4];
	int numIntSounds;
	float refDist;
	float falloff;

	RVBHeliAbilitySpec_t abilities[RVB_MAX_HELI_ABILITIES];
	int numAbilities;
};

struct RVBWalkCabinSpec_t
{
	bool enabled;
	Vector mins;
	Vector maxs;
	const char* exitAttachment;
	Vector exitPos;
};

//-----------------------------------------------------------------------------
// Complete Shared Vehicle Specification
//-----------------------------------------------------------------------------
struct RVBVehicleSpec_t
{
	const char* classname;
	const char* baseClassname;
	const char* printName;
	const char* category;
	const char* model;
	RVBVehicleKind_t kind;
	bool spawnable;

	float mass;
	Vector inertia;			// roll, pitch, yaw (kg*m^2)
	float spawnHeight;
	float maxHealth;

	RVBEngineClass_t engineClass;
	bool hideOccupants;
	bool passengerWeapons;
	bool driverWeapons;
	bool lightVehicle;
	bool explodeOnDestroy;
	bool autoStart;
	bool hillHold;
	bool absEnabled;
	bool tractionControl;
	float tcMin;
	float tcSlip;
	bool awdDefault;
	int defaultSkin;
	float engineMaxKW;

	const char* seatModel;
	Vector seatOffset;
	const char* driverAnim;
	const char* passengerAnim;
	RVBSeatSpec_t seats[RVB_MAX_SEATS];
	int numSeats;

	RVBAttachPoint_t attachPoints[24];
	int numAttachPoints;

	RVBWeaponSpec_t weapons[RVB_MAX_WEAPONS];
	int numWeapons;

	RVBArmorSpec_t armor;
	RVBERASpec_t era;
	RVBAmmoRackSpec_t ammoRack;
	RVBSmokeLauncherSpec_t smokeLaunchers;
	RVBATFaceResist_t atFaceResist;
	float atReferenceDamage;
	int atHitsToKill;
	float blastResist;
	float crashThreshold;
	float crashScale;
	bool crashChassisFloor;
	bool smallArmsChassisFloor;
	int armoredGlassOverride;		// -1 = auto, 0 = false, 1 = true

	RVBComponentSpec_t components[RVB_MAX_COMPONENTS];
	int numComponents;

	float fuelCapacity;
	float fuelBSFC;
	float fuelIdle;

	RVBLightSpec_t lights[RVB_MAX_LIGHTS];
	int numLights;
	RVBEmergencySpec_t emergency;
	float headlightFOVLow;
	float headlightFOVHigh;
	float headlightFarLow;
	float headlightFarHigh;
	const char* headlightTexture;

	float cameraDistance;
	float cameraHeight;

	RVBWheelSpec_t wheels[RVB_MAX_WHEELS];
	int numWheels;
	float wheelRadius;
	float wheelWidth;
	float wheelMass;
	float unsprungMass;
	float tireStiffness;
	float tireDamping;
	float tireHealth;
	float wheelHealth;
	float hubRadius;
	bool tireRunFlat;
	const char* wheelGibModel;

	RVBAxleSpec_t axles[RVB_MAX_AXLES];
	int numAxles;
	float centerDiffLock;

	RVBTrackSpec_t tracks[RVB_MAX_TRACKS];
	int numTracks;
	RVBTrackSteerSpec_t trackSteer;
	float trackTexPerUnit;

	RVBEngineSpec_t engine;
	RVBTransSpec_t transmission;
	RVBSteeringSpec_t steering;
	RVBAeroSpec_t aero;
	RVBTireConfig_t tireConfig;
	RVBSoundsSpec_t sounds;
	float soundPitchExp;
	bool soundEqualPower;

	RVBSkinSpec_t skins[RVB_MAX_SKINS];
	int numSkins;
	const char* turretGibModel;
	float turretGibMass;
	RVBTurretBodygroup_t turretBodygroups[8];
	int numTurretBodygroups;
	int loaderSeat;			// 1-based, 0 = none

	RVBBoatSpec_t boat;
	RVBHeliSpec_t heli;
	RVBWalkCabinSpec_t walkCabin;
};

//-----------------------------------------------------------------------------
// Surface Data Table
//-----------------------------------------------------------------------------
struct RVBSurfaceDef_t
{
	float mu;
	float rr;
	bool loose;
	bool mark;
	int dustR, dustG, dustB;
	float dustAlpha;
	const char* skidSound;
};

const RVBSurfaceDef_t* RVB_GetSurfaceDef(int matType);

//-----------------------------------------------------------------------------
// Shared Math & Utility Functions
//-----------------------------------------------------------------------------
float RVB_Approach(float cur, float target, float rateDt);
float RVB_AngleDiff(float a, float b);
float RVB_Curve(const RVBTorquePoint_t* pts, int count, float x);
int   RVB_Quantize(float val, float minVal, float maxVal, int bits);
float RVB_Dequantize(int q, float minVal, float maxVal, int bits);

bool  RVB_IsAntiTankDamage(const CTakeDamageInfo& info, float refDamage);
bool  RVB_IsVehicleEntity(CBaseEntity* pEnt);
CBaseEntity* RVB_GetPlayerVehicle(CBasePlayer* pPlayer);
int   RVB_GetPlayerSeatIndex(CBasePlayer* pPlayer);

// Shared ConVars
extern ConVar rvb_damage;
extern ConVar rvb_fuel;
extern ConVar rvb_fuel_scale;
extern ConVar rvb_collision_damage;
extern ConVar rvb_thermal_auto;
extern ConVar rvb_glass;
extern ConVar rvb_skidmarks;

#ifdef CLIENT_DLL
extern ConVar rvb_lod;
extern ConVar rvb_fov;
extern ConVar rvb_crosshair;
extern ConVar rvb_hud;
extern ConVar rvb_chase_cam;
extern ConVar rvb_heli_sens;
extern ConVar rvb_turret_sens;
#endif

#endif // RVB_SHAREDDEFS_H